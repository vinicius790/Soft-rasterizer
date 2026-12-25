#include "raster/gltf.hpp"
#include "raster/obj.hpp"
#include "raster/mesh.hpp"
#include "raster/scene.hpp"
#include "raster/texture.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace {
using namespace raster;
static_assert(sizeof(Color) == 4u, "SDL viewer requires tightly packed RGBA8 Color");

bool load_scene_argument(int argc, char** argv, Scene& scene, std::unique_ptr<GltfAsset>& gltf,
                         std::unique_ptr<ObjAsset>& obj, std::shared_ptr<Mesh>& loaded_mesh) {
    if (argc < 2) {
        auto cube = std::make_shared<Mesh>(make_cube());
        SceneObject object; object.mesh = cube;
        object.material.base_color_factor = {0.72f, 0.31f, 0.12f, 1.0f};
        object.material.metallic = 0.2f; object.material.roughness = 0.34f;
        scene.add_object(std::move(object));
        return true;
    }
    const std::filesystem::path path = std::filesystem::u8path(argv[1]);
    std::string extension = path.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::string error;
    if (extension == ".gltf" || extension == ".glb") {
        gltf = std::make_unique<GltfAsset>();
        if (!load_gltf(path.string(), *gltf, {}, &error)) {
            std::cerr << "Unable to load glTF asset: " << error << '\n';
            return false;
        }
        scene = std::move(gltf->scene);
        if (!gltf->report.warnings.empty()) {
            for (const std::string& warning : gltf->report.warnings) std::cerr << "glTF warning: " << warning << '\n';
        }
        return !scene.objects.empty();
    }
    if (extension == ".obj") {
        obj = std::make_unique<ObjAsset>();
        if (!load_obj_asset(path.string(), *obj, {}, &error)) { std::cerr << "Unable to load OBJ asset: " << error << '\n'; return false; }
        scene = std::move(obj->scene);
        for (const std::string& warning : obj->warnings) std::cerr << "OBJ warning: " << warning << '\n';
        return !scene.objects.empty();
    }
    loaded_mesh = std::make_shared<Mesh>();
    bool loaded = false;
    if (extension == ".rmesh") loaded = load_mesh_binary(path.string(), *loaded_mesh, &error);
    else error = "supported inputs are .gltf, .glb, .obj and .rmesh";
    if (!loaded) { std::cerr << "Unable to load asset: " << error << '\n'; return false; }
    SceneObject object; object.mesh = loaded_mesh;
    scene.add_object(std::move(object));
    return true;
}
}

int main(int argc, char** argv) {
    using namespace raster;
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::cerr << "SDL_Init failed: " << SDL_GetError() << '\n';
        return 1;
    }
    SDL_Window* window = SDL_CreateWindow("Soft Rasterizer 10.0.0 — CPU Viewer", 1280, 720,
                                          SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!window) {
        std::cerr << "SDL_CreateWindow failed: " << SDL_GetError() << '\n';
        SDL_Quit(); return 1;
    }
    SDL_Renderer* renderer = SDL_CreateRenderer(window, nullptr);
    if (!renderer) {
        std::cerr << "SDL_CreateRenderer failed: " << SDL_GetError() << '\n';
        SDL_DestroyWindow(window); SDL_Quit(); return 1;
    }
    (void)SDL_SetRenderVSync(renderer, 1);

    Scene scene;
    std::unique_ptr<GltfAsset> gltf;
    std::unique_ptr<ObjAsset> obj;
    std::shared_ptr<Mesh> loaded_mesh;
    if (!load_scene_argument(argc, argv, scene, gltf, obj, loaded_mesh)) {
        SDL_DestroyRenderer(renderer); SDL_DestroyWindow(window); SDL_Quit(); return 2;
    }
    if (scene.directional_lights.empty()) scene.directional_lights.push_back({normalize(Vec3{0.4f, 1.0f, 0.6f}), {1, 0.96f, 0.9f}, 2.2f});
    if (scene.point_lights.empty()) scene.point_lights.push_back({{2.5f, 2.0f, 3.0f}, {0.35f, 0.55f, 1.0f}, 18.0f, 8.0f});
    if (scene.ambient_irradiance.x < 0.01f) scene.ambient_irradiance = {0.045f, 0.045f, 0.045f};

    Camera camera;
    camera.position = {0.0f, 1.0f, 4.5f}; camera.target = {0, 0, 0};
    RenderContext context;
    SceneRenderOptions options; options.context = &context; options.pipeline.worker_threads = 0u;
    Framebuffer framebuffer(1280, 720, 1);
    SDL_Texture* texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
                                             framebuffer.width, framebuffer.height);
    if (!texture) {
        std::cerr << "SDL_CreateTexture failed: " << SDL_GetError() << '\n';
        SDL_DestroyRenderer(renderer); SDL_DestroyWindow(window); SDL_Quit(); return 1;
    }

    std::vector<Mat4> base_models;
    base_models.reserve(scene.objects.size());
    for (const SceneObject& object : scene.objects) base_models.push_back(object.model);
    bool running = true;
    bool animate = gltf == nullptr;
    const Uint64 start = SDL_GetTicks();
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) running = false;
            else if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE) running = false;
            else if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_SPACE) animate = !animate;
            else if (event.type == SDL_EVENT_WINDOW_RESIZED) {
                int width = 0, height = 0;
                if (SDL_GetWindowSize(window, &width, &height) && width > 0 && height > 0) {
                    framebuffer.resize(width, height, 1);
                    SDL_DestroyTexture(texture);
                    texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, width, height);
                    if (!texture) { std::cerr << "SDL texture resize failed: " << SDL_GetError() << '\n'; running = false; }
                }
            }
        }
        if (!running) break;
        if (animate && !scene.objects.empty()) {
            const float seconds = static_cast<float>(SDL_GetTicks() - start) * 0.001f;
            const Mat4 rotation = rotate_y(seconds * 0.35f);
            for (size_t i = 0; i < scene.objects.size(); ++i) scene.objects[i].model = rotation * base_models[i];
        }
        framebuffer.clear({18, 22, 31, 255}, 1.0f);
        try { (void)render_scene(scene, camera, framebuffer, options); }
        catch (const std::exception& exception) { std::cerr << "Rendering failed: " << exception.what() << '\n'; running = false; break; }
        if (!SDL_UpdateTexture(texture, nullptr, framebuffer.color.data(), framebuffer.width * static_cast<int>(sizeof(Color))) ||
            !SDL_RenderClear(renderer) || !SDL_RenderTexture(renderer, texture, nullptr, nullptr)) {
            std::cerr << "SDL presentation failed: " << SDL_GetError() << '\n'; running = false; break;
        }
        SDL_RenderPresent(renderer);
    }
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
