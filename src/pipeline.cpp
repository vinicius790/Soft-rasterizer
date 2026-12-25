#include "raster/pipeline.hpp"

#include <algorithm>
#include <array>
#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace raster {
namespace {

/** Context-owned worker pool: amortizes thread creation across meshes and scene objects. */
class TileTaskPool {
public:
    explicit TileTaskPool(unsigned maximum_workers) : maximum_workers_(std::clamp(maximum_workers, 1u, 32u)) {}
    ~TileTaskPool() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stopping_=true;
        }
        condition_.notify_all();
        for (std::thread& worker:workers_) if (worker.joinable()) worker.join();
    }
    TileTaskPool(const TileTaskPool&)=delete;
    TileTaskPool& operator=(const TileTaskPool&)=delete;

    // Grow lazily to the largest requested concurrent worker budget. A draw
    // requesting N workers creates at most N-1 background workers; the caller
    // participates as the final worker.
    void ensure_workers(unsigned requested_background_workers) {
        std::lock_guard<std::mutex> growth_lock(growth_mutex_);
        requested_background_workers=std::min(requested_background_workers,maximum_workers_ - 1u);
        while (workers_.size()<requested_background_workers) {
            workers_.emplace_back([this]{ worker_loop(); });
        }
    }

    std::future<void> submit(std::function<void()> function) {
        auto task=std::make_shared<std::packaged_task<void()>>(std::move(function));
        std::future<void> result=task->get_future();
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stopping_) throw std::runtime_error("raster worker pool is stopping");
            tasks_.emplace_back([task]{(*task)();});
        }
        condition_.notify_one();
        return result;
    }
    static bool is_worker_thread() noexcept { return worker_thread_; }

private:
    void worker_loop() {
        worker_thread_=true;
        for (;;) {
            std::function<void()> task;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                condition_.wait(lock,[this]{return stopping_||!tasks_.empty();});
                if (stopping_&&tasks_.empty()) break;
                task=std::move(tasks_.front()); tasks_.pop_front();
            }
            task();
        }
        worker_thread_=false;
    }
    unsigned maximum_workers_ = 1u;
    std::vector<std::thread> workers_;
    std::deque<std::function<void()>> tasks_;
    std::mutex mutex_;
    std::mutex growth_mutex_;
    std::condition_variable condition_;
    bool stopping_=false;
    inline static thread_local bool worker_thread_=false;
};

} // namespace

struct RenderContext::Impl {
    explicit Impl(unsigned workers) : maximum_workers(std::clamp(workers, 1u, 32u)), pool(maximum_workers) {}
    unsigned maximum_workers;
    TileTaskPool pool;
};

RenderContext::RenderContext(unsigned worker_threads) {
    if (worker_threads == 0u) {
        worker_threads = std::thread::hardware_concurrency();
        if (worker_threads == 0u) worker_threads = 1u;
    }
    impl_ = std::make_unique<Impl>(worker_threads);
}
RenderContext::~RenderContext() = default;
RenderContext::RenderContext(RenderContext&&) noexcept = default;
RenderContext& RenderContext::operator=(RenderContext&&) noexcept = default;
unsigned RenderContext::worker_count() const noexcept { return impl_ ? impl_->maximum_workers : 1u; }

namespace {
RenderContext& default_render_context() {
    static RenderContext context;
    return context;
}

VSOut lerp_vs(const VSOut& a,const VSOut& b,float t) {
    VSOut o;
    o.clip=a.clip+(b.clip-a.clip)*t;
    o.light_clip=a.light_clip+(b.light_clip-a.light_clip)*t;
    o.world_pos=lerp(a.world_pos,b.world_pos,t);
    o.normal=lerp(a.normal,b.normal,t);
    o.uv=lerp(a.uv,b.uv,t);
    o.color=a.color+(b.color-a.color)*t;
    o.tangent=a.tangent+(b.tangent-a.tangent)*t;
    o.front_face_sign=a.front_face_sign+(b.front_face_sign-a.front_face_sign)*t;
    return o;
}

void clip_against_plane(const std::vector<VSOut>& in,int plane,std::vector<VSOut>& out) {
    out.clear();
    if (in.empty()) return;
    out.reserve(in.size()+1);
    for (size_t i=0;i<in.size();++i) {
        const VSOut& cur=in[i];
        const VSOut& prev=in[(i+in.size()-1)%in.size()];
        const float dc=clip_plane_dist(cur.clip,plane);
        const float dp=clip_plane_dist(prev.clip,plane);
        const bool cin=dc>=-1.0e-6f;
        const bool pin=dp>=-1.0e-6f;
        if (cin!=pin) out.push_back(lerp_vs(prev,cur,clip_intersect_t(dp,dc)));
        if (cin) out.push_back(cur);
    }
}

struct ScreenVert {
    float x=0,y=0,z=1,inv_w=0;
    Vec3 world_pos_over_w{},normal_over_w{};
    Vec4 color_over_w{};
    Vec2 uv_over_w{};
    Vec4 light_clip_over_w{};
    Vec4 tangent_over_w{};
};

ScreenVert to_screen(const VSOut& v,int vp_x,int vp_y,int vp_w,int vp_h) {
    const float inv_w=1.0f/v.clip.w;
    const float nx=v.clip.x*inv_w,ny=v.clip.y*inv_w,nz=v.clip.z*inv_w;
    ScreenVert s;
    viewport_transform(nx,ny,nz,vp_x,vp_y,vp_w,vp_h,s.x,s.y,s.z);
    s.inv_w=inv_w;
    s.world_pos_over_w=v.world_pos*inv_w;
    s.normal_over_w=v.normal*inv_w;
    s.uv_over_w=v.uv*inv_w;
    s.color_over_w=v.color*inv_w;
    s.light_clip_over_w=v.light_clip*inv_w;
    s.tangent_over_w=v.tangent*inv_w;
    return s;
}

struct Primitive {
    ScreenVert v[3];
    double area=0.0;
    int min_x=0,max_x=-1,min_y=0,max_y=-1;
};

inline double edge(const ScreenVert& a,const ScreenVert& b,double x,double y) {
    return (static_cast<double>(b.x)-a.x)*(y-a.y)-(static_cast<double>(b.y)-a.y)*(x-a.x);
}

inline bool top_left(const ScreenVert& a,const ScreenVert& b) {
    const float dx=b.x-a.x;
    const float dy=b.y-a.y;
    return dy<0.0f || (dy==0.0f && dx>0.0f);
}

struct SamplePos { float x,y; };

const std::array<SamplePos,8>& sample_pattern(int samples) {
    static const std::array<SamplePos,8> s1{{{0.5f,0.5f},{0,0},{0,0},{0,0},{0,0},{0,0},{0,0},{0,0}}};
    static const std::array<SamplePos,8> s2{{{0.25f,0.25f},{0.75f,0.75f},{0,0},{0,0},{0,0},{0,0},{0,0},{0,0}}};
    static const std::array<SamplePos,8> s4{{{0.375f,0.125f},{0.875f,0.375f},{0.125f,0.625f},{0.625f,0.875f},{0,0},{0,0},{0,0},{0,0}}};
    static const std::array<SamplePos,8> s8{{{0.5625f,0.3125f},{0.4375f,0.6875f},{0.8125f,0.5625f},{0.3125f,0.1875f},
                                             {0.1875f,0.8125f},{0.0625f,0.4375f},{0.6875f,0.9375f},{0.9375f,0.0625f}}};
    switch(samples){case 1:return s1;case 2:return s2;case 4:return s4;default:return s8;}
}

void raster_triangle(const Primitive& p,const Pipeline& pipe,Framebuffer& fb,
                     int tile_min_x,int tile_min_y,int tile_max_x,int tile_max_y) {
    const ScreenVert& a=p.v[0];
    const ScreenVert& b=p.v[1];
    const ScreenVert& c=p.v[2];
    const int min_x=std::max(p.min_x,tile_min_x), max_x=std::min(p.max_x,tile_max_x);
    const int min_y=std::max(p.min_y,tile_min_y), max_y=std::min(p.max_y,tile_max_y);
    if (min_x>max_x || min_y>max_y) return;

    const bool tl0=top_left(b,c),tl1=top_left(c,a),tl2=top_left(a,b);
    const double inv_area=1.0/p.area;
    const double dw0dx=(static_cast<double>(b.y)-c.y)*inv_area;
    const double dw0dy=(static_cast<double>(c.x)-b.x)*inv_area;
    const double dw1dx=(static_cast<double>(c.y)-a.y)*inv_area;
    const double dw1dy=(static_cast<double>(a.x)-c.x)*inv_area;
    const double dw2dx=(static_cast<double>(a.y)-b.y)*inv_area;
    const double dw2dy=(static_cast<double>(b.x)-a.x)*inv_area;
    const std::array<SamplePos,8>& positions=sample_pattern(fb.samples);

    for (int y=min_y;y<=max_y;++y) {
        for (int x=min_x;x<=max_x;++x) {
            for (int sample=0;sample<fb.samples;++sample) {
                const double px=static_cast<double>(x)+positions[static_cast<size_t>(sample)].x;
                const double py=static_cast<double>(y)+positions[static_cast<size_t>(sample)].y;
                const double e0=edge(b,c,px,py),e1=edge(c,a,px,py),e2=edge(a,b,px,py);
                if (!(e0>0.0 || (e0==0.0 && tl0)) ||
                    !(e1>0.0 || (e1==0.0 && tl1)) ||
                    !(e2>0.0 || (e2==0.0 && tl2))) continue;

                const float w0=static_cast<float>(e0*inv_area);
                const float w1=static_cast<float>(e1*inv_area);
                const float w2=static_cast<float>(e2*inv_area);
                const float z=w0*a.z+w1*b.z+w2*c.z;
                if (!std::isfinite(z) || z<0.0f || z>1.0f) continue;
                const size_t index=fb.idx(x,y,sample);
                if (pipe.config.depth_test && !(z<fb.depth[index])) continue;

                const float q=w0*a.inv_w+w1*b.inv_w+w2*c.inv_w;
                if (!std::isfinite(q) || q<=1.0e-20f) continue;
                const float inv_q=1.0f/q;
                const Vec2 U=a.uv_over_w*w0+b.uv_over_w*w1+c.uv_over_w*w2;
                const Vec2 Ux=a.uv_over_w*static_cast<float>(dw0dx)+b.uv_over_w*static_cast<float>(dw1dx)+c.uv_over_w*static_cast<float>(dw2dx);
                const Vec2 Uy=a.uv_over_w*static_cast<float>(dw0dy)+b.uv_over_w*static_cast<float>(dw1dy)+c.uv_over_w*static_cast<float>(dw2dy);
                const float qx=static_cast<float>(dw0dx)*a.inv_w+static_cast<float>(dw1dx)*b.inv_w+static_cast<float>(dw2dx)*c.inv_w;
                const float qy=static_cast<float>(dw0dy)*a.inv_w+static_cast<float>(dw1dy)*b.inv_w+static_cast<float>(dw2dy)*c.inv_w;
                FSIn fin;
                fin.world_pos=(a.world_pos_over_w*w0+b.world_pos_over_w*w1+c.world_pos_over_w*w2)*inv_q;
                fin.normal=(a.normal_over_w*w0+b.normal_over_w*w1+c.normal_over_w*w2)*inv_q;
                fin.uv=U*inv_q;
                const float q2=q*q;
                fin.uv_dx=(Ux*q-U*qx)/q2;
                fin.uv_dy=(Uy*q-U*qy)/q2;
                fin.color=(a.color_over_w*w0+b.color_over_w*w1+c.color_over_w*w2)*inv_q;
                fin.light_clip=(a.light_clip_over_w*w0+b.light_clip_over_w*w1+c.light_clip_over_w*w2)*inv_q;
                fin.depth=z;
                fin.tangent=(a.tangent_over_w*w0+b.tangent_over_w*w1+c.tangent_over_w*w2)*inv_q;

                if (pipe.config.color_write) {
                    const FragmentOutput output=pipe.fs?pipe.fs(fin):FragmentOutput{fin.color};
                    if (output.discard) continue;
                    const Vec3 src_rgb=finite(output.color)?output.color:Vec3{};
                    const float src_alpha=std::clamp(std::isfinite(output.alpha)?output.alpha:1.0f,0.0f,1.0f);
                    if (pipe.config.blend_mode==BlendMode::Opaque) {
                        fb.color[index]=Color::from_float(src_rgb,src_alpha);
                        if (fb.hdr_enabled) fb.hdr_color[index]=src_rgb;
                    } else {
                        auto decode=[](uint8_t channel) {
                            const float v=static_cast<float>(channel)/255.0f;
                            return v<=0.04045f?v/12.92f:std::pow((v+0.055f)/1.055f,2.4f);
                        };
                        const Vec3 dst=fb.hdr_enabled?fb.hdr_color[index]:Vec3{decode(fb.color[index].r),decode(fb.color[index].g),decode(fb.color[index].b)};
                        Vec3 composed{};
                        if (pipe.config.blend_mode==BlendMode::Alpha) composed=src_rgb*src_alpha+dst*(1.0f-src_alpha);
                        else composed=dst+src_rgb*src_alpha;
                        const float dst_alpha=static_cast<float>(fb.color[index].a)/255.0f;
                        const float out_alpha=pipe.config.blend_mode==BlendMode::Alpha?src_alpha+dst_alpha*(1.0f-src_alpha):dst_alpha;
                        fb.color[index]=Color::from_float(composed,out_alpha);
                        if (fb.hdr_enabled) fb.hdr_color[index]=composed;
                    }
                }
                if (pipe.config.depth_write) fb.depth[index]=z;
            }
        }
    }
}

} // namespace

void clip_triangle(const VSOut v[3],std::vector<VSOut>& out_tris) {
    out_tris.clear();
    if (!finite(v[0].clip)||!finite(v[1].clip)||!finite(v[2].clip)) return;
    std::vector<VSOut> poly{v[0],v[1],v[2]},tmp;
    for (int plane=0;plane<6;++plane) {
        clip_against_plane(poly,plane,tmp);
        poly.swap(tmp);
        if (poly.size()<3) return;
    }
    for (size_t i=1;i+1<poly.size();++i) {
        out_tris.push_back(poly[0]);
        out_tris.push_back(poly[i]);
        out_tris.push_back(poly[i+1]);
    }
}

void Pipeline::draw_mesh(const Mesh& mesh,Framebuffer& fb) const {
    if (fb.width<=0||fb.height<=0||fb.samples<=0) throw std::invalid_argument("draw_mesh requires a valid framebuffer");
    if (!vs) throw std::invalid_argument("draw_mesh requires a vertex shader");
    if (mesh.indices.size()%3!=0) throw std::invalid_argument("mesh index count must be divisible by three");
    for (uint32_t index:mesh.indices) if (index>=mesh.vertices.size()) throw std::invalid_argument("mesh contains an out-of-range vertex index");
    if (mesh.indices.empty()) return;
    if (config.tile_size<4||config.tile_size>256) throw std::invalid_argument("tile_size must be in [4,256]");

    if (config.viewport_w<0||config.viewport_h<0) throw std::invalid_argument("viewport dimensions must be zero (default) or positive");
    const int vp_w=config.viewport_w>0?config.viewport_w:fb.width;
    const int vp_h=config.viewport_h>0?config.viewport_h:fb.height;
    const int vp_x=config.viewport_x,vp_y=config.viewport_y;
    if (vp_w<=0||vp_h<=0) throw std::invalid_argument("viewport dimensions must be positive");
    const int clip_min_x=std::max(0,vp_x),clip_min_y=std::max(0,vp_y);
    const int clip_max_x=static_cast<int>(std::min<int64_t>(fb.width-1,static_cast<int64_t>(vp_x)+vp_w-1));
    const int clip_max_y=static_cast<int>(std::min<int64_t>(fb.height-1,static_cast<int64_t>(vp_y)+vp_h-1));
    if (clip_min_x>clip_max_x||clip_min_y>clip_max_y) return;

    std::vector<Primitive> primitives;
    std::vector<VSOut> clipped;
    std::vector<VSOut> vertex_cache;
    std::vector<uint8_t> vertex_cache_valid;
    if (config.cache_vertex_outputs) {
        vertex_cache.resize(mesh.vertices.size());
        vertex_cache_valid.assign(mesh.vertices.size(),0u);
    }
    auto shade_vertex=[&](uint32_t index) -> VSOut {
        if (!config.cache_vertex_outputs) return vs(mesh.vertices[index]);
        if (vertex_cache_valid[index]==0u) {
            vertex_cache[index]=vs(mesh.vertices[index]);
            vertex_cache_valid[index]=1u;
        }
        return vertex_cache[index];
    };
    for (size_t i=0;i<mesh.indices.size();i+=3) {
        VSOut v[3]={shade_vertex(mesh.indices[i]),shade_vertex(mesh.indices[i+1]),shade_vertex(mesh.indices[i+2])};
        auto valid_vertex=[](const VSOut& o) {
            return finite(o.clip)&&finite(o.light_clip)&&finite(o.world_pos)&&finite(o.normal)&&finite(o.uv)&&finite(o.color)&&finite(o.tangent);
        };
        if (!valid_vertex(v[0])||!valid_vertex(v[1])||!valid_vertex(v[2])) continue;
        clip_triangle(v,clipped);
        for (size_t t=0;t+2<clipped.size();t+=3) {
            if (clipped[t].clip.w<=kEpsilon||clipped[t+1].clip.w<=kEpsilon||clipped[t+2].clip.w<=kEpsilon) continue;
            Primitive p;
            p.v[0]=to_screen(clipped[t],vp_x,vp_y,vp_w,vp_h);
            p.v[1]=to_screen(clipped[t+1],vp_x,vp_y,vp_w,vp_h);
            p.v[2]=to_screen(clipped[t+2],vp_x,vp_y,vp_w,vp_h);
            double area=edge(p.v[0],p.v[1],p.v[2].x,p.v[2].y);
            if (!std::isfinite(area)||std::fabs(area)<1.0e-10) continue;
            const float orientation_sign=(clipped[t].front_face_sign<0.0f)?-1.0f:1.0f;
            if (config.backface_cull&&area*static_cast<double>(orientation_sign)<=0.0) continue;
            if (area<0.0) { std::swap(p.v[1],p.v[2]); area=-area; }
            p.area=area;
            const float minxf=std::min({p.v[0].x,p.v[1].x,p.v[2].x});
            const float maxxf=std::max({p.v[0].x,p.v[1].x,p.v[2].x});
            const float minyf=std::min({p.v[0].y,p.v[1].y,p.v[2].y});
            const float maxyf=std::max({p.v[0].y,p.v[1].y,p.v[2].y});
            // Clamp in floating-point space before converting to int. Viewports
            // may be partly outside the framebuffer and can otherwise overflow
            // the integer conversion even though the visible intersection is small.
            p.min_x=static_cast<int>(std::max<double>(clip_min_x,std::floor(static_cast<double>(minxf))-1.0));
            p.max_x=static_cast<int>(std::min<double>(clip_max_x,std::ceil(static_cast<double>(maxxf))+1.0));
            p.min_y=static_cast<int>(std::max<double>(clip_min_y,std::floor(static_cast<double>(minyf))-1.0));
            p.max_y=static_cast<int>(std::min<double>(clip_max_y,std::ceil(static_cast<double>(maxyf))+1.0));
            if (p.min_x<=p.max_x&&p.min_y<=p.max_y) primitives.push_back(p);
        }
    }
    if (primitives.empty()) return;

    const int tiles_x=(fb.width+config.tile_size-1)/config.tile_size;
    const int tiles_y=(fb.height+config.tile_size-1)/config.tile_size;
    const size_t tile_count=static_cast<size_t>(tiles_x)*static_cast<size_t>(tiles_y);
    std::vector<size_t> tile_counts(tile_count,0u);
    auto visit_primitive_tiles=[&](const Primitive& p,auto&& callback) {
        const int tx0=p.min_x/config.tile_size,tx1=p.max_x/config.tile_size;
        const int ty0=p.min_y/config.tile_size,ty1=p.max_y/config.tile_size;
        for (int ty=ty0;ty<=ty1;++ty) for (int tx=tx0;tx<=tx1;++tx)
            callback(static_cast<size_t>(ty)*static_cast<size_t>(tiles_x)+static_cast<size_t>(tx));
    };
    for (const Primitive& p:primitives) visit_primitive_tiles(p,[&](size_t tile){
        if (tile_counts[tile]==std::numeric_limits<size_t>::max()) throw std::length_error("tile bin count overflow");
        ++tile_counts[tile];
    });
    std::vector<size_t> bin_offsets(tile_count+1u,0u);
    for (size_t tile=0;tile<tile_count;++tile) {
        if (tile_counts[tile]>std::numeric_limits<size_t>::max()-bin_offsets[tile])
            throw std::length_error("tile bin storage size overflow");
        bin_offsets[tile+1u]=bin_offsets[tile]+tile_counts[tile];
    }
    std::vector<size_t> bin_primitive_ids(bin_offsets.back());
    std::vector<size_t> bin_cursor(bin_offsets.begin(),bin_offsets.end()-1);
    for (size_t id=0;id<primitives.size();++id)
        visit_primitive_tiles(primitives[id],[&](size_t tile){bin_primitive_ids[bin_cursor[tile]++]=id;});

    auto process_tile=[&](size_t tile) {
        const int tx=static_cast<int>(tile%static_cast<size_t>(tiles_x));
        const int ty=static_cast<int>(tile/static_cast<size_t>(tiles_x));
        const int x0=tx*config.tile_size,y0=ty*config.tile_size;
        const int x1=std::min(fb.width-1,x0+config.tile_size-1);
        const int y1=std::min(fb.height-1,y0+config.tile_size-1);
        for (size_t entry=bin_offsets[tile];entry<bin_offsets[tile+1u];++entry)
            raster_triangle(primitives[bin_primitive_ids[entry]],*this,fb,x0,y0,x1,y1);
    };

    RenderContext& active_context = context ? *context : default_render_context();
    if (!active_context.impl_) throw std::invalid_argument("Pipeline RenderContext has been moved from");
    unsigned workers = config.worker_threads == 0u ? active_context.worker_count() : config.worker_threads;
    workers = std::min(workers, active_context.worker_count());
    workers = std::min<unsigned>(workers, static_cast<unsigned>(std::min<size_t>(tile_count, 32u)));
    // Small draws are faster without scheduling; scene rendering often contains
    // many small meshes, for which a serial fast path avoids scheduler overhead.
    if (workers<=1u||tile_count<=4u||primitives.size()<32u||TileTaskPool::is_worker_thread()) {
        for (size_t tile=0;tile<tile_count;++tile) process_tile(tile);
    } else {
        TileTaskPool& pool=active_context.impl_->pool;
        pool.ensure_workers(workers - 1u);
        {
            std::atomic<size_t> next_tile{0};
            std::atomic<bool> stop{false};
            auto worker=[&]() {
                try {
                    while (!stop.load(std::memory_order_relaxed)) {
                        const size_t tile=next_tile.fetch_add(1,std::memory_order_relaxed);
                        if (tile>=tile_count) break;
                        process_tile(tile);
                    }
                } catch (...) {
                    stop.store(true,std::memory_order_relaxed);
                    throw;
                }
            };
            std::vector<std::future<void>> futures;
            futures.reserve(workers-1u);
            std::exception_ptr worker_error;
            try {
                for (unsigned i=1u;i<workers;++i) futures.push_back(pool.submit(worker));
            } catch (...) {
                stop.store(true,std::memory_order_relaxed);
                worker_error=std::current_exception();
            }
            if (!worker_error) {
                try { worker(); } catch (...) { worker_error=std::current_exception(); }
            }
            for (std::future<void>& future:futures) {
                try { future.get(); }
                catch (...) { if (!worker_error) worker_error=std::current_exception(); }
            }
            if (worker_error) std::rethrow_exception(worker_error);
        }
    }
}

ShadowMap render_shadow_map(const Mesh& mesh,const Mat4& light_mvp,int width,int height,unsigned worker_threads,bool backface_cull) {
    Framebuffer fb(width,height);
    fb.clear({0,0,0,255},1.0f);
    Pipeline pipe;
    pipe.config.backface_cull=backface_cull;
    pipe.config.depth_test=true;
    pipe.config.color_write=false;
    pipe.config.worker_threads=worker_threads;
    pipe.vs=[light_mvp](const Vertex& in) {
        VSOut out;
        out.clip=light_mvp*Vec4(in.position,1.0f);
        out.light_clip=out.clip;
        out.world_pos=in.position;
        out.normal=in.normal;
        out.uv=in.uv;
        return out;
    };
    pipe.draw_mesh(mesh,fb);
    ShadowMap result(width,height);
    result.depth=std::move(fb.depth);
    return result;
}

} // namespace raster
