// D3D11 port of the ROG time/frequency height field. Shared stereo FFT
// history feeds one texture upload, independent of output resolution.
struct NativeHeightField {
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11Texture2D> heights;
    ComPtr<ID3D11ShaderResourceView> bins;
    ComPtr<ID3D11Buffer> constants,indices;
    ComPtr<ID3D11RasterizerState> raster;
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11DepthStencilView> depth;
    ComPtr<ID2D1Bitmap1> bitmap;
    ComPtr<ID3D11DeviceContext> deferred;
    int w=0,h=0;
    UINT count=0;
    bool failed=false;
    static constexpr auto shader=R"HLSL(
cbuffer Rig : register(b0) {
    float4 camera; // cos/sin yaw, cos/sin elevation
    float4 scale;
    float4 model;  // height, depth, palette, style
    float4 look;   // key, reverse, closed, smoothing
    float4 stream; // oldest, span, exposure
};
Texture2D<float> heights : register(t0);
struct V {
    float4 position : SV_POSITION;
    float3 normal : NORMAL;
    float3 world : TEXCOORD0;
    float2 uv : TEXCOORD1;
    float2 signal : TEXCOORD2;
};
float sampleAt(int t,int b) {
    int row=((int)stream.x+192-(int)stream.y+clamp(t,0,(int)stream.y-1))%192;
    return heights.Load(int3(clamp(b,0,111),row,0));
}
float sampleTime(float t,int b) {
    int i=(int)floor(t);
    return lerp(sampleAt(i,b),sampleAt(i+1,b),frac(t));
}
V vertex(uint id:SV_VertexID) {
    V o;
    int i=id%114, j=id/114;
    bool border=i==0 || i==113 || j==0 || j==193;
    float t=saturate((j-1)/191.);
    float f=saturate((i-1)/111.);
    float u=t*(stream.y-1);
    int b=clamp(i-1,0,111);
    float c=sampleTime(u,b),a=sampleTime(u-1,b),d=sampleTime(u+1,b);
    float l=sampleTime(u,b-1),r=sampleTime(u,b+1);
    float v=lerp(c,(a+l+d+r+4*c)/8.,look.w);
    float amp=border && look.z>.5 ? 0 : v;
    float signZ=look.y>.5?-1:1;
    float3 world=float3((t*2-1)*model.y,(amp-.5)*model.x,(1-2*f)*signZ);
    float3 forward=float3(camera.y*camera.z,-camera.w,-camera.x*camera.z);
    float3 right=float3(camera.x,0,camera.y);
    float3 up=float3(camera.y*camera.w,camera.z,-camera.x*camera.w);
    float z=3.36+dot(world,forward);
    o.position=float4(float2(dot(world,right),dot(world,up))*scale.xy+scale.zw*z,z-.75,z);
    o.uv=float2(t,f);
    o.world=world;
    o.normal=normalize(float3((a-d)*stream.y*model.x/(4*model.y),1,(r-l)*signZ*27.75*model.x));
    float occlusion=saturate((a+d+l+r-4*c)*.64);
    o.signal=float2(amp,occlusion);
    return o;
}
float3 palette(float t) {
    const float3 rog[8]={float3(34,44,44),float3(52,63,67),float3(70,79,89),float3(90,93,111),
                       float3(113,110,134),float3(141,130,156),float3(171,152,178),float3(201,174,200)};
    const float3 studio[8]={float3(14,20,31),float3(22,46,73),float3(31,87,123),float3(40,161,161),
                          float3(96,223,181),float3(247,189,86),float3(255,118,58),float3(255,242,178)};
    float k=7*saturate(t*1.25);
    int j=min(6,(int)k);
    float3 a=model.z>.5?rog[j]:studio[j];
    float3 b=model.z>.5?rog[j+1]:studio[j+1];
    return lerp(a,b,k-j)/255.;
}
float4 pixel(V v):SV_TARGET {
    float3 n=normalize(v.normal);
    float3 toEye=normalize(3.36*float3(-camera.y*camera.z,camera.w,camera.x*camera.z)-v.world);
    float3 key=normalize(float3(-.46,.75,.48));
    float3 halfV=normalize(key+toEye);
    float ambient=.55-.16*look.x;
    float diffuse=ambient+(.57+.21*look.x)*saturate(dot(n,key));
    float spec=pow(saturate(dot(halfV,n)),22.)*.32;
    float rim=pow(1-saturate(dot(toEye,n)),3)*.20;
    float3 color=palette(v.signal.x);
    color=(color*diffuse+float3(.86,.91,1)*(spec+rim))*(1-.6*v.signal.y)*stream.z;
    float2 coord=v.uv*float2(32,28);
    float2 lineWidth=max(fwidth(coord),.001);
    float2 edge=abs(frac(coord+.5)-.5)/lineWidth;
    float mesh=1-saturate(min(edge.x,edge.y));
    if(model.w>1.5) color=lerp(float3(.035,.047,.068),color*1.5,mesh);
    else if(model.w>.5) {
        float g=v.signal.x*16;
        float isoline=1-saturate(abs(frac(g+.5)-.5)/max(.001,fwidth(g)));
        color=color*.73+isoline*float3(.46,.53,.58);
    } else color+=mesh*.022;
    return float4(saturate(color),1);
}
)HLSL";

    bool init(ID3D11Device* device) {
        ComPtr<ID3DBlob> vertex,pixel,errors;
        auto compile=[&](const char* fn,const char* profile,ID3DBlob** blob) {
            errors.Reset();
            if(SUCCEEDED(D3DCompile(shader,std::strlen(shader),nullptr,nullptr,nullptr,fn,profile,
                                    D3DCOMPILE_OPTIMIZATION_LEVEL3,0,blob,&errors))) return true;
            if(errors) std::fprintf(stderr,"Meter shader: %s\n",(const char*)errors->GetBufferPointer());
            return false;
        };
        if(!compile("vertex","vs_5_0",&vertex) || !compile("pixel","ps_5_0",&pixel)) return false;
        if(FAILED(device->CreateVertexShader(vertex->GetBufferPointer(),vertex->GetBufferSize(),nullptr,&vs)) ||
           FAILED(device->CreatePixelShader(pixel->GetBufferPointer(),pixel->GetBufferSize(),nullptr,&ps)) ||
           FAILED(device->CreateDeferredContext(0,&deferred))) return false;
        std::vector<uint16_t> triangles;
        constexpr int stride=Spectrum3D::cols+2;
        for(int j=0;j<=Spectrum3D::rows;++j) for(int i=0;i<=Spectrum3D::cols;++i) {
            int a=j*stride+i;
            for(int index:{a,a+1,a+stride,a+stride,a+1,a+1+stride}) triangles.push_back(uint16_t(index));
        }
        count=UINT(triangles.size());
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth=count*2;desc.Usage=D3D11_USAGE_IMMUTABLE;desc.BindFlags=D3D11_BIND_INDEX_BUFFER;
        D3D11_SUBRESOURCE_DATA data{};data.pSysMem=triangles.data();
        if(FAILED(device->CreateBuffer(&desc,&data,&indices))) return false;
        desc.ByteWidth=sizeof(Spectrum3D::Parameters);desc.Usage=D3D11_USAGE_DEFAULT;desc.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        if(FAILED(device->CreateBuffer(&desc,nullptr,&constants))) return false;
        D3D11_TEXTURE2D_DESC tex{};
        tex.Width=Spectrum3D::cols;tex.Height=Spectrum3D::rows;tex.MipLevels=tex.ArraySize=tex.SampleDesc.Count=1;
        tex.Format=DXGI_FORMAT_R32_FLOAT;tex.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        if(FAILED(device->CreateTexture2D(&tex,nullptr,&heights)) ||
           FAILED(device->CreateShaderResourceView(heights.Get(),nullptr,&bins))) return false;
        D3D11_RASTERIZER_DESC rs{};
        rs.FillMode=D3D11_FILL_SOLID;rs.CullMode=D3D11_CULL_NONE;rs.DepthClipEnable=TRUE;
        return SUCCEEDED(device->CreateRasterizerState(&rs,&raster));
    }


    bool resize(ID3D11Device* device,ID2D1DeviceContext* dc,int width,int height) {
        if(bitmap && width==w && height==h) return true;
        bitmap.Reset();target.Reset();depth.Reset();
        w=width;h=height;
        D3D11_TEXTURE2D_DESC tex{};
        tex.Width=w;tex.Height=h;tex.MipLevels=tex.ArraySize=tex.SampleDesc.Count=1;
        tex.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
        tex.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
        ComPtr<ID3D11Texture2D> color,z;
        if(FAILED(device->CreateTexture2D(&tex,nullptr,&color)) ||
           FAILED(device->CreateRenderTargetView(color.Get(),nullptr,&target))) return false;
        tex.Format=DXGI_FORMAT_D24_UNORM_S8_UINT;tex.BindFlags=D3D11_BIND_DEPTH_STENCIL;
        if(FAILED(device->CreateTexture2D(&tex,nullptr,&z)) ||
           FAILED(device->CreateDepthStencilView(z.Get(),nullptr,&depth))) return false;
        ComPtr<IDXGISurface> surface;
        if(FAILED(color.As(&surface))) return false;
        auto props=D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
              D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_IGNORE));
        return SUCCEEDED(dc->CreateBitmapFromDxgiSurface(surface.Get(),&props,&bitmap));
    }
    bool draw(ID3D11Device* device,ID3D11DeviceContext* immediate,ID2D1DeviceContext* dc,
              const Spectrum3D& scene,Rect rect,float dpi) {
        if(failed || !device || !dc || !immediate) return false;
        if(!vs && !init(device)) {failed=true;return false;}
        // Cap the off-screen target even on a 4K display. Supersample tiny panes.
        const float scale=std::min({std::max(dpi,rect.w<400?2.f:1.f),2048.f/rect.w,1440.f/rect.h});
        if(!resize(device,dc,std::max(1,int(rect.w*scale)),std::max(1,int(rect.h*scale)))) return false;
        auto* ctx=deferred.Get();
        ctx->UpdateSubresource(heights.Get(),0,nullptr,scene.heights.data(),Spectrum3D::cols*sizeof(float),0);
        ctx->UpdateSubresource(constants.Get(),0,nullptr,&scene.parameters,0,0);
        const float background[]={.05f,.06f,.08f,1};
        ctx->OMSetRenderTargets(1,target.GetAddressOf(),depth.Get());
        ctx->ClearRenderTargetView(target.Get(),background);
        ctx->ClearDepthStencilView(depth.Get(),D3D11_CLEAR_DEPTH,1,0);
        D3D11_VIEWPORT viewport{0,0,float(w),float(h),0,1};
        ctx->RSSetViewports(1,&viewport);ctx->RSSetState(raster.Get());
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->IASetIndexBuffer(indices.Get(),DXGI_FORMAT_R16_UINT,0);
        ctx->VSSetShader(vs.Get(),nullptr,0);ctx->PSSetShader(ps.Get(),nullptr,0);
        ctx->VSSetConstantBuffers(0,1,constants.GetAddressOf());
        ctx->PSSetConstantBuffers(0,1,constants.GetAddressOf());
        ctx->VSSetShaderResources(0,1,bins.GetAddressOf());
        ctx->DrawIndexed(count,0,0);
        ComPtr<ID3D11CommandList> list;
        if(FAILED(ctx->FinishCommandList(FALSE,&list))) return false;
        immediate->ExecuteCommandList(list.Get(),TRUE);
        dc->DrawBitmap(bitmap.Get(),D2D1::RectF(rect.x,rect.y,rect.x+rect.w,rect.y+rect.h),
                       1.f,D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        return true;
    }
};
