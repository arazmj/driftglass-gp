#include "Platform.h"
#include "Checks.h"
#include "Scene.h"

#include <d3d11.h>
#include <dxgi1_2.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>

namespace gp
{
namespace
{
using Microsoft::WRL::ComPtr;
using Texture = ComPtr<ID3D11Texture2D>;
using View = ComPtr<ID3D11ShaderResourceView>;
using Target = ComPtr<ID3D11RenderTargetView>;
using Depth = ComPtr<ID3D11DepthStencilView>;
using Buffer = ComPtr<ID3D11Buffer>;
using Layout = ComPtr<ID3D11InputLayout>;
using VS = ComPtr<ID3D11VertexShader>;
using PS = ComPtr<ID3D11PixelShader>;
constexpr auto hdr = DXGI_FORMAT_R16G16B16A16_FLOAT, display = DXGI_FORMAT_B8G8R8A8_UNORM;
constexpr auto depth = DXGI_FORMAT_D32_FLOAT;

struct Batch
{
    Buffer vertices, indices;
    UINT count;
};

struct Shader
{
    const void* data;
    DWORD size;
    explicit Shader(const wchar_t* name)
    {
        const auto entry = FindResourceW(nullptr,name,RT_RCDATA);
        require(entry != nullptr,"Missing embedded Direct3D shader");
        data = LockResource(LoadResource(nullptr,entry));
        size = SizeofResource(nullptr,entry);
        require(data && size,"Cannot load embedded Direct3D shader");
    }
};

constexpr D3D11_INPUT_ELEMENT_DESC worldElements[]{
    {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,offsetof(gpu::Vertex,position),D3D11_INPUT_PER_VERTEX_DATA,0},
    {"NORMAL",0,DXGI_FORMAT_R32G32B32_FLOAT,0,offsetof(gpu::Vertex,normal),D3D11_INPUT_PER_VERTEX_DATA,0},
    {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,offsetof(gpu::Vertex,uv),D3D11_INPUT_PER_VERTEX_DATA,0},
    {"TANGENT",0,DXGI_FORMAT_R32G32B32_FLOAT,0,offsetof(gpu::Vertex,tangent),D3D11_INPUT_PER_VERTEX_DATA,0},
    {"COLOR",0,DXGI_FORMAT_R8G8B8A8_UNORM,0,offsetof(gpu::Vertex,color),D3D11_INPUT_PER_VERTEX_DATA,0}
};
constexpr D3D11_INPUT_ELEMENT_DESC shadowElements[]{worldElements[0],worldElements[2]};
constexpr D3D11_INPUT_ELEMENT_DESC glyphElements[]{
    {"POSITION",0,DXGI_FORMAT_R32G32_FLOAT,0,offsetof(gpu::OverlayVertex,position),D3D11_INPUT_PER_VERTEX_DATA,0},
    {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,offsetof(gpu::OverlayVertex,uv),D3D11_INPUT_PER_VERTEX_DATA,0},
    {"COLOR",0,DXGI_FORMAT_R8G8B8A8_UNORM,0,offsetof(gpu::OverlayVertex,color),D3D11_INPUT_PER_VERTEX_DATA,0},
    {"TEXCOORD",1,DXGI_FORMAT_R32_UINT,0,offsetof(gpu::OverlayVertex,image),D3D11_INPUT_PER_VERTEX_DATA,0}
};
}

struct Renderer::Impl
{
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<IDXGIFactory2> factory;
    ComPtr<IDXGISwapChain1> swap;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<ID3D11DepthStencilState> writeDepth, readDepth;
    ComPtr<ID3D11RasterizerState> raster, bias;
    ComPtr<ID3D11BlendState> blend;
    VS fullscreen, worldVertex, shadowVertex, glyphVertex;
    PS skyColor, worldColor, shadowLeaf, finishColor, glyphColor;
    Layout worldLayout, shadowLayout, glyphLayout;
    Texture scene, multisample, offscreen;
    Target color, output;
    Depth zbuffer, sunDepth;
    View textures[12], resolved, glyphs, logo, atlas;
    std::weak_ptr<world::District> district;
    Buffer frame, object, overlay;
    std::vector<Batch> buffers;
    size_t staticEnd = 0, overlayCapacity = 0;
    Scene level;
    Overlay ui;
    ViewSize size{};
    int width = 0, height = 0;
    UINT samples = 0;
    bool warp, lowPower;

    explicit Impl(bool cpu) : warp(cpu)
    {
        constexpr D3D_FEATURE_LEVEL level11 = D3D_FEATURE_LEVEL_11_0;
        check(D3D11CreateDevice(nullptr,warp ? D3D_DRIVER_TYPE_WARP : D3D_DRIVER_TYPE_HARDWARE,
                                nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,&level11,1,D3D11_SDK_VERSION,
                                &device,nullptr,&ctx),"A Direct3D 11 feature level 11.0 device is required");
        ComPtr<IDXGIDevice> dxgi;
        ComPtr<IDXGIAdapter> adapter;
        DXGI_ADAPTER_DESC info{};
        check(device.As(&dxgi),"Cannot access DXGI");
        check(dxgi->GetAdapter(&adapter),"Cannot access the graphics adapter");
        check(adapter->GetDesc(&info),"Cannot identify the graphics adapter");
        check(adapter->GetParent(IID_PPV_ARGS(&factory)),"Cannot access the display factory");
        lowPower = warp || info.DedicatedVideoMemory < 1536*1024*1024;
        if (warp) printf("D3D11 WARP, feature level 11.0: %ls\n",info.Description);
        check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&wic)),
              "Windows Imaging Component unavailable");
        pipelines();
        frame = buffer(D3D11_BIND_CONSTANT_BUFFER,sizeof(gpu::Frame));
        object = buffer(D3D11_BIND_CONSTANT_BUFFER,sizeof(gpu::Instance));
        ID3D11Buffer* constants[]{frame.Get(),object.Get()};
        ctx->VSSetConstantBuffers(0,2,constants);
        ctx->PSSetConstantBuffers(0,2,constants);
        for (int i = 0; i < 10; ++i) textures[i+1] = image(Maps[i],i >= 6 && i <= 8);
        logo = image("Wordmark");
        const int side = Overlay::atlasSize;
        auto atlas = texture(DXGI_FORMAT_R8_UNORM,side,side,D3D11_BIND_SHADER_RESOURCE);
        ctx->UpdateSubresource(atlas.Get(),0,nullptr,ui.buildAtlas().data(),side,0);
        glyphs = view(atlas);
        level.loadModels(uploader());
        staticEnd = buffers.size();
    }

    void pipelines()
    {
        auto vertex = [&](const wchar_t* name, VS& vs, std::span<const D3D11_INPUT_ELEMENT_DESC> layout, Layout* out) {
            Shader code(name);
            check(device->CreateVertexShader(code.data,code.size,nullptr,&vs),"Invalid vertex shader");
            if (out) check(device->CreateInputLayout(layout.data(),UINT(layout.size()),code.data,code.size,
                                                      out->GetAddressOf()),"Incompatible vertex layout");
        };
        auto pixel = [&](const wchar_t* name, PS& ps) {
            Shader code(name);
            check(device->CreatePixelShader(code.data,code.size,nullptr,&ps),"Invalid pixel shader");
        };
        vertex(L"FULLSCREEN",fullscreen,{},nullptr);
        vertex(L"WORLDVERTEX",worldVertex,worldElements,std::addressof(worldLayout));
        vertex(L"SHADOWVERTEX",shadowVertex,shadowElements,std::addressof(shadowLayout));
        vertex(L"GLYPHVERTEX",glyphVertex,glyphElements,std::addressof(glyphLayout));
        pixel(L"SKYCOLOR",skyColor);
        pixel(L"WORLDCOLOR",worldColor);
        pixel(L"SHADOWLEAF",shadowLeaf);
        pixel(L"FINISHCOLOR",finishColor);
        pixel(L"GLYPHCOLOR",glyphColor);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        D3D11_RASTERIZER_DESC rs{};
        rs.FillMode = D3D11_FILL_SOLID;
        rs.CullMode = D3D11_CULL_NONE;
        rs.DepthClipEnable = rs.MultisampleEnable = TRUE;
        check(device->CreateRasterizerState(&rs,&raster),"Cannot initialize rasterization");
        rs.DepthBias = 1;
        rs.SlopeScaledDepthBias = 1.38f;
        rs.DepthBiasClamp = 0.002f;
        check(device->CreateRasterizerState(&rs,&bias),"Cannot initialize shadow rasterization");
        D3D11_DEPTH_STENCIL_DESC ds{};
        ds.DepthEnable = TRUE;
        ds.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
        ds.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        check(device->CreateDepthStencilState(&ds,&writeDepth),"Cannot set up opaque depth");
        ds.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        check(device->CreateDepthStencilState(&ds,&readDepth),"Cannot set up transparent depth");
        D3D11_BLEND_DESC alpha{};
        alpha.RenderTarget[0] = {TRUE,D3D11_BLEND_SRC_ALPHA,D3D11_BLEND_INV_SRC_ALPHA,D3D11_BLEND_OP_ADD,
            D3D11_BLEND_ONE,D3D11_BLEND_ZERO,D3D11_BLEND_OP_ADD,
            D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE};
        check(device->CreateBlendState(&alpha,&blend),"Cannot initialize alpha blending");
        for (UINT i = 0; i < 4; ++i)
        {
            D3D11_SAMPLER_DESC desc{};
            desc.AddressU = i < 2 ? D3D11_TEXTURE_ADDRESS_WRAP : D3D11_TEXTURE_ADDRESS_CLAMP;
            desc.AddressV = desc.AddressW = i ? D3D11_TEXTURE_ADDRESS_CLAMP : D3D11_TEXTURE_ADDRESS_WRAP;
            desc.Filter = i == 0 ? D3D11_FILTER_ANISOTROPIC : i == 3 ? D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT :
                          D3D11_FILTER_MIN_MAG_MIP_LINEAR;
            desc.MaxAnisotropy = 4;
            desc.MaxLOD = D3D11_FLOAT32_MAX;
            desc.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
            ComPtr<ID3D11SamplerState> sampler;
            check(device->CreateSamplerState(&desc,&sampler),"Cannot initialize texture filtering");
            ctx->PSSetSamplers(i,1,sampler.GetAddressOf());
        }
    }

    Texture texture(DXGI_FORMAT format, int w, int h, UINT flags, UINT count = 1, bool mips = false)
    {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = w;
        desc.Height = h;
        desc.MipLevels = mips ? 0 : 1;
        desc.ArraySize = 1;
        desc.Format = format;
        desc.SampleDesc.Count = count;
        desc.Usage = flags ? D3D11_USAGE_DEFAULT : D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = flags ? 0 : D3D11_CPU_ACCESS_READ;
        desc.BindFlags = flags;
        if (mips) desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
        Texture result;
        check(device->CreateTexture2D(&desc,nullptr,&result),"Cannot allocate graphics memory");
        return result;
    }

    View view(const Texture& data)
    {
        View result;
        check(device->CreateShaderResourceView(data.Get(),nullptr,&result),"Cannot sample a game texture");
        return result;
    }

    View image(const std::string& name, bool srgb = false)
    {
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> bitmap;
        ComPtr<IWICFormatConverter> rgba;
        check(wic->CreateDecoderFromFilename(resourcePath(name+".png").c_str(),nullptr,GENERIC_READ,
                                              WICDecodeMetadataCacheOnLoad,&decoder),("Cannot open "+name+".png").c_str());
        check(decoder->GetFrame(0,&bitmap),"Cannot decode a game image");
        check(wic->CreateFormatConverter(&rgba),"Cannot prepare RGBA colors");
        check(rgba->Initialize(bitmap.Get(),GUID_WICPixelFormat32bppRGBA,WICBitmapDitherTypeNone,nullptr,0,
                               WICBitmapPaletteTypeCustom),"Cannot convert a game image");
        UINT w, h;
        check(rgba->GetSize(&w,&h),"Cannot measure a game image");
        require(w && h && w <= 4096 && h <= 4096,"Invalid texture dimensions");
        std::vector<BYTE> pixels(w*h*4);
        check(rgba->CopyPixels(nullptr,w*4,UINT(pixels.size()),pixels.data()),"Cannot read game pixels");
        auto data = texture(srgb ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM,w,h,
                            D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET,1,true);
        auto result = view(data);
        ctx->UpdateSubresource(data.Get(),0,nullptr,pixels.data(),4*w,0);
        ctx->GenerateMips(result.Get());
        return result;
    }

    Buffer buffer(UINT flags, size_t bytes, const void* data = nullptr)
    {
        require(bytes && bytes <= UINT_MAX,"Unexpected graphics buffer size");
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth = UINT(bytes);
        desc.BindFlags = flags;
        desc.Usage = data ? D3D11_USAGE_IMMUTABLE : D3D11_USAGE_DYNAMIC;
        desc.CPUAccessFlags = data ? 0 : D3D11_CPU_ACCESS_WRITE;
        const D3D11_SUBRESOURCE_DATA init{data,0,0};
        Buffer result;
        check(device->CreateBuffer(&desc,data ? &init : nullptr,&result),"Cannot allocate geometry or constants");
        return result;
    }

    Scene::Upload uploader()
    {
        return [this](const std::vector<gpu::Vertex>& v, const std::vector<int>& i) {
            Batch batch;
            batch.vertices = buffer(D3D11_BIND_VERTEX_BUFFER,v.size()*sizeof(v[0]),v.data());
            if (!i.empty()) batch.indices = buffer(D3D11_BIND_INDEX_BUFFER,i.size()*sizeof(i[0]),i.data());
            batch.count = UINT(i.empty() ? v.size() : i.size());
            buffers.push_back(std::move(batch));
            return buffers.size()-1;
        };
    }

    void update(const Buffer& target, const void* data, size_t bytes)
    {
        D3D11_MAPPED_SUBRESOURCE dst{};
        check(ctx->Map(target.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&dst),"Cannot upload the current frame");
        memcpy(dst.pData,data,bytes);
        ctx->Unmap(target.Get(),0);
    }

    void resize(const Game& game)
    {
        const auto next = viewSize(width,height,game,lowPower);
        const int w = next.width, h = next.height;
        UINT count = 1;
        if (game.detail != 2 && w*h <= 3300000)
        {
            for (UINT n = game.detail == 1 ? 4 : 2; n >= 2; n /= 2)
            {
                UINT a = 0, b = 0;
                if (SUCCEEDED(device->CheckMultisampleQualityLevels(hdr,n,&a)) && a &&
                    SUCCEEDED(device->CheckMultisampleQualityLevels(depth,n,&b)) && b) { count = n; break; }
            }
        }
        if (size.width != w || size.height != h || samples != count)
        {
            color.Reset();
            multisample.Reset();
            resolved.Reset();
            zbuffer.Reset();
            scene = texture(hdr,w,h,D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
            resolved = view(scene);
            if (count > 1) multisample = texture(hdr,w,h,D3D11_BIND_RENDER_TARGET,count);
            check(device->CreateRenderTargetView(count > 1 ? multisample.Get() : scene.Get(),nullptr,&color),
                  "Cannot create the HDR render target");
            auto z = texture(depth,w,h,D3D11_BIND_DEPTH_STENCIL,count);
            check(device->CreateDepthStencilView(z.Get(),nullptr,&zbuffer),"Cannot create the depth buffer");
            samples = count;
        }
        if (size.shadow != next.shadow)
        {
            auto shadow = texture(DXGI_FORMAT_R32_TYPELESS,next.shadow,next.shadow,
                                  D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE);
            D3D11_DEPTH_STENCIL_VIEW_DESC dst{};
            dst.Format = depth;
            dst.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
            check(device->CreateDepthStencilView(shadow.Get(),&dst,&sunDepth),"Cannot create the shadow map");
            D3D11_SHADER_RESOURCE_VIEW_DESC src{};
            src.Format = DXGI_FORMAT_R32_FLOAT;
            src.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            src.Texture2D.MipLevels = 1;
            check(device->CreateShaderResourceView(shadow.Get(),&src,&textures[11]),"Cannot sample the shadow map");
        }
        size = next;
    }

    void viewport(int x, int w, int h)
    {
        const D3D11_VIEWPORT area{float(x),0,float(w),float(h),0,1};
        ctx->RSSetViewports(1,&area);
    }

    void pipeline(const VS& vs, const PS& ps, const Layout& layout = {})
    {
        ctx->VSSetShader(vs.Get(),nullptr,0);
        ctx->PSSetShader(ps.Get(),nullptr,0);
        ctx->IASetInputLayout(layout.Get());
    }

    void draw(const Draw& entry)
    {
        const auto& mesh = buffers[entry.buffer];
        update(object,&entry.object,sizeof entry.object);
        constexpr UINT stride = sizeof(gpu::Vertex), offset = 0;
        ctx->IASetVertexBuffers(0,1,mesh.vertices.GetAddressOf(),&stride,&offset);
        if (mesh.indices)
        {
            ctx->IASetIndexBuffer(mesh.indices.Get(),DXGI_FORMAT_R32_UINT,0);
            ctx->DrawIndexed(mesh.count,0,0);
        }
        else ctx->Draw(mesh.count,0);
    }

    void renderView(const gpu::Frame& lens, const std::vector<Draw>& list, int x, int w)
    {
        update(frame,&lens,sizeof lens);
        // The shadow and HDR textures alternate between outputs and shader
        // inputs. Release both bindings before starting the next driver's view.
        ID3D11ShaderResourceView* none[2]{};
        ctx->PSSetShaderResources(11,2,none);
        ctx->OMSetRenderTargets(0,nullptr,sunDepth.Get());
        ctx->ClearDepthStencilView(sunDepth.Get(),D3D11_CLEAR_DEPTH,1,0);
        ctx->OMSetDepthStencilState(writeDepth.Get(),0);
        ctx->OMSetBlendState(nullptr,nullptr,UINT_MAX);
        ctx->RSSetState(bias.Get());
        viewport(0,size.shadow,size.shadow);
        ctx->PSSetShaderResources(8,1,textures[8].GetAddressOf());
        for (bool leaves : {false,true})
        {
            pipeline(shadowVertex,leaves ? shadowLeaf : PS{},shadowLayout);
            for (const auto& entry : list)
                if (entry.casts && (entry.object.surface == gpu::Foliage) == leaves) draw(entry);
        }
        ctx->RSSetState(raster.Get());
        viewport(0,size.width,size.height);
        ctx->OMSetRenderTargets(1,color.GetAddressOf(),zbuffer.Get());
        ctx->ClearDepthStencilView(zbuffer.Get(),D3D11_CLEAR_DEPTH,1,0);
        ID3D11ShaderResourceView* maps[12];
        for (int i = 0; i < 12; ++i) maps[i] = textures[i].Get();
        ctx->PSSetShaderResources(0,12,maps);
        ctx->OMSetDepthStencilState(readDepth.Get(),0);
        pipeline(fullscreen,skyColor);
        ctx->Draw(3,0);
        pipeline(worldVertex,worldColor,worldLayout);
        for (bool alpha : {false,true})
        {
            ctx->OMSetDepthStencilState(alpha ? readDepth.Get() : writeDepth.Get(),0);
            ctx->OMSetBlendState(alpha ? blend.Get() : nullptr,nullptr,UINT_MAX);
            for (const auto& entry : list)
                if (entry.lit && (entry.object.surface >= gpu::Fence && entry.object.surface <= gpu::Ghost) == alpha)
                    draw(entry);
        }
        ctx->OMSetRenderTargets(1,output.GetAddressOf(),nullptr);
        ctx->OMSetBlendState(nullptr,nullptr,UINT_MAX);
        if (samples > 1) ctx->ResolveSubresource(scene.Get(),0,multisample.Get(),0,hdr);
        ctx->PSSetShaderResources(12,1,resolved.GetAddressOf());
        viewport(x,w,height);
        pipeline(fullscreen,finishColor);
        ctx->Draw(3,0);
    }

    void render(const Game& game)
    {
        if (game.world && game.world->map && district.lock()!=game.world->map)
        {
            constexpr int side=world::MapPixels;
            auto bitmap=texture(display,side,side,D3D11_BIND_SHADER_RESOURCE);
            ctx->UpdateSubresource(bitmap.Get(),0,nullptr,game.world->map->pixels.data(),side*4,0);
            atlas=view(bitmap);
            district=game.world->map;
        }
        if (game.page==Page::World)
        {
            // The RGB-only overlay normally preserves alpha from the 3D pass, which this page skips.
            constexpr float opaque[] = {0,0,0,1};
            ctx->ClearRenderTargetView(output.Get(),opaque);
            ctx->OMSetRenderTargets(1,output.GetAddressOf(),nullptr);
            ctx->RSSetState(raster.Get());
            ui.draw(game,width,height,{},nullptr);
            drawOverlay();
            return;
        }
        if (game.street() && game.world->scene)
        {
            buffers.resize(staticEnd);
            if (level.course!=0) textures[0]=image(Skies[0],true);
            level.loadWorld(*game.world->scene,uploader());
            game.world->scene.reset();
        }
        else if (!game.street() && (level.street || level.course!=game.track().id))
        {
            buffers.resize(staticEnd);
            textures[0] = image(Skies[game.track().id],true);
            level.loadTrack(game.track(),uploader());
        }
        resize(game);
        const auto cars = game.displayedCars();
        gpu::Frame views[2]{};
        const int count = game.split() ? 2 : 1;
        for (int i = 0; i < count; ++i)
        {
            auto list = level.draws(views[i],game,cars,i,size);
            const int x = width*i/count;
            renderView(views[i],list,x,width*(i+1)/count-x);
        }
        ui.draw(game,width,height,cars,views);
        drawOverlay();
    }

    void drawOverlay()
    {
        viewport(0,width,height);
        pipeline(glyphVertex,glyphColor,glyphLayout);
        ctx->OMSetBlendState(blend.Get(),nullptr,UINT_MAX);
        ctx->PSSetShaderResources(13,1,glyphs.GetAddressOf());
        ctx->PSSetShaderResources(14,1,logo.GetAddressOf());
        ctx->PSSetShaderResources(15,1,atlas.GetAddressOf());
        constexpr UINT stride = sizeof(gpu::OverlayVertex), offset = 0;
        if (overlayCapacity < ui.vertices.size())
        {
            overlayCapacity = ui.vertices.size()*2;
            overlay = buffer(D3D11_BIND_VERTEX_BUFFER,overlayCapacity*stride);
        }
        update(overlay,ui.vertices.data(),ui.vertices.size()*stride);
        ctx->IASetVertexBuffers(0,1,overlay.GetAddressOf(),&stride,&offset);
        ctx->Draw(UINT(ui.vertices.size()),0);
        ctx->OMSetRenderTargets(0,nullptr,nullptr);
    }

    HRESULT present(const Game& game, HWND window)
    {
        RECT rect{};
        require(GetClientRect(window,&rect),"Cannot query the game window");
        if (rect.right <= 0 || rect.bottom <= 0) return DXGI_STATUS_OCCLUDED;
        if (!swap || width != rect.right || height != rect.bottom)
        {
            width = rect.right;
            height = rect.bottom;
            output.Reset();
            offscreen.Reset();
            if (!swap)
            {
                DXGI_SWAP_CHAIN_DESC1 desc{};
                desc.Width = width;
                desc.Height = height;
                desc.Format = display;
                desc.SampleDesc.Count = 1;
                desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
                desc.BufferCount = 2;
                desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
                check(factory->CreateSwapChainForHwnd(device.Get(),window,&desc,nullptr,nullptr,&swap),
                      "Cannot create the DXGI swap chain");
                check(factory->MakeWindowAssociation(window,DXGI_MWA_NO_ALT_ENTER),"Cannot configure the window");
            }
            else check(swap->ResizeBuffers(0,width,height,DXGI_FORMAT_UNKNOWN,0),"Cannot resize the display");
            Texture back;
            check(swap->GetBuffer(0,IID_PPV_ARGS(&back)),"Cannot get the display buffer");
            check(device->CreateRenderTargetView(back.Get(),nullptr,&output),"Cannot render to the display");
        }
        render(game);
        auto result = swap->Present(warp ? 0 : 1,0);
        check(result,"Direct3D presentation failed");
        return result;
    }

    void save(const fs::path& path)
    {
        auto staging = texture(display,width,height,0);
        ctx->CopyResource(staging.Get(),offscreen.Get());
        const UINT pitch = 4*width;
        std::vector<BYTE> pixels(pitch*height);
        D3D11_MAPPED_SUBRESOURCE src{};
        check(ctx->Map(staging.Get(),0,D3D11_MAP_READ,0,&src),"Cannot read back the rendered frame");
        for (int y = 0; y < height; ++y)
            memcpy(pixels.data()+y*pitch,static_cast<const BYTE*>(src.pData)+y*src.RowPitch,pitch);
        ctx->Unmap(staging.Get(),0);
        unsigned lo = 255, hi = 0;
        for (int y = height/4; y < 3*height/4; y += 7)
            for (int x = width/4; x < 3*width/4; x += 7)
            {
                require(pixels[y*pitch+x*4+3] == 255,"Transparent Direct3D frame");
                unsigned green = pixels[y*pitch+x*4+1];
                lo = std::min(lo,green);
                hi = std::max(hi,green);
            }
        require(hi-lo >= 40,"Blank Direct3D frame");
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapEncoder> encoder;
        ComPtr<IWICBitmapFrameEncode> png;
        check(wic->CreateStream(&stream),"Cannot create PNG stream");
        check(stream->InitializeFromFilename(path.c_str(),GENERIC_WRITE),"Cannot open PNG output");
        check(wic->CreateEncoder(GUID_ContainerFormatPng,nullptr,&encoder),"Cannot load PNG encoder");
        check(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache),"Cannot initialize PNG encoder");
        check(encoder->CreateNewFrame(&png,nullptr),"Cannot create PNG frame");
        check(png->Initialize(nullptr),"Cannot initialize PNG frame");
        check(png->SetSize(width,height),"Invalid PNG dimensions");
        WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
        check(png->SetPixelFormat(&format),"Unsupported PNG colors");
        require(format == GUID_WICPixelFormat32bppBGRA,"Unexpected PNG conversion");
        check(png->WritePixels(height,pitch,UINT(pixels.size()),pixels.data()),"Cannot save PNG data");
        check(png->Commit(),"Cannot write PNG frame");
        check(encoder->Commit(),"Cannot finish PNG file");
    }
};

Renderer::Renderer(bool warp) : impl(std::make_unique<Impl>(warp)) {}
Renderer::~Renderer() = default;
Hit Renderer::hit(float x, float y) const { return impl->ui.hit(x,y); }
HRESULT Renderer::present(const Game& game, HWND window) { return impl->present(game,window); }

void Renderer::offscreen(const Game& game, int width, int height, const fs::path& capture)
{
    auto& r = *impl;
    if (!r.offscreen || r.width != width || r.height != height)
    {
        r.width = width;
        r.height = height;
        r.offscreen = r.texture(display,width,height,D3D11_BIND_RENDER_TARGET);
        check(r.device->CreateRenderTargetView(r.offscreen.Get(),nullptr,&r.output),"Cannot render offscreen");
    }
    r.render(game);
    if (!capture.empty()) r.save(capture);
}
}
