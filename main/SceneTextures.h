// 功能导读  加载、缓存和绘制分开读。背景由地点编号决定，标题页的校徽使用自己的绘制位置。
// 跨文件追踪  F24。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
//
// E07  天  把场景图和校徽分开画
// 按地点编号读取贴图并缓存。背景资源缺失时用底色代替，校徽单独绘制在角落。
// 自测  比较宿舍和图书馆的背景，指出校徽的定位依据。
#pragma once
#include <gdiplus.h>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#pragma comment(lib, "gdiplus.lib")

// Decode each location once. The ordinary GDI frame only needs one blit per repaint.
class SceneTextures {
public:
    // F24.01  加载阶段先把原图准备成可绘制的资源，按名称保留，后面反复绘制就不用反复读图。
    void load(const std::filesystem::path& directory, int width, int height) {
        Gdiplus::GdiplusStartupInput options;
        if (Gdiplus::GdiplusStartup(&token_, &options, nullptr) != Gdiplus::Ok) return;
        source_ = CreateCompatibleDC(nullptr);
        const auto logoPath = directory.parent_path() / "branding" / "shu_logo.png";
        auto logo = std::make_unique<Gdiplus::Bitmap>(logoPath.c_str());
        if (logo->GetLastStatus() == Gdiplus::Ok && logo->GetWidth() && logo->GetHeight())
            logo_ = std::move(logo);
        for (const auto* id : {"dorm","canteen","store","library","westgate","club"}) {
            auto path = directory / (std::string(id) + ".png");
            Gdiplus::Bitmap image(path.c_str());
            if (image.GetLastStatus() != Gdiplus::Ok || !image.GetHeight()) continue;
            prepare(image, id, width, height, Light::Reading);
            prepare(image, "campus/" + std::string(id), width, 314, Light::Campus);
            prepare(image, "postcard/" + std::string(id), 300, 132, Light::Clear);
            const std::string place(id);
            if (place == "westgate") prepare(image, "title", width, height, Light::Title);
            if (place == "dorm" || place == "westgate" || place == "library")
                prepare(image, "ending/" + place, 392, 510, Light::Clear);
        }
        for (const auto* id : {"opening", "roommate", "senior", "xuejie"}) {
            auto path = directory.parent_path() / "story" / (std::string(id) + ".png");
            Gdiplus::Bitmap image(path.c_str());
            if (image.GetLastStatus() == Gdiplus::Ok && image.GetHeight())
                prepare(image, "story/" + std::string(id), 392, 510, Light::Clear);
        }
    }
    bool draw(HDC dc, const std::string& id, int width, int height, int x=0, int y=0) const {
        auto it=frames_.find(id);
        if (!source_ || it==frames_.end()) return false;
        auto old=SelectObject(source_,it->second);
        bool ok=BitBlt(dc,x,y,width,height,source_,0,0,SRCCOPY)!=FALSE;
        SelectObject(source_,old);
        return ok;
    }
    // 校徽有单独的绘制功能。right 和 top 决定靠右、靠上的位置。
    void drawLogo(HDC dc, int right, int top) const {
        // 如果没有校徽资源，直接结束这次校徽绘制。
        if (!logo_) return;
        constexpr float height = 62.0f;
        const float width = height * logo_->GetWidth() / logo_->GetHeight();
        const Gdiplus::RectF bounds(right - width, float(top), width, height);
        Gdiplus::Graphics g(dc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBilinear);
        Gdiplus::SolidBrush backing(Gdiplus::Color(190, 221, 228, 237));
        g.FillEllipse(&backing, bounds.X - 6, bounds.Y - 4, bounds.Width + 12, bounds.Height + 8);
        g.DrawImage(logo_.get(), bounds);
    }

    ~SceneTextures() {
        logo_.reset();
        if (source_) DeleteDC(source_);
        for (const auto& frame : frames_) DeleteObject(frame.second);
        if (token_) Gdiplus::GdiplusShutdown(token_);
    }
private:
    // 只在加载时缩放、裁切和压暗文字区，鼠标悬停仅复制缓存。
    enum class Light { Clear, Reading, Campus, Title };
    void prepare(Gdiplus::Bitmap& image, const std::string& key, int width, int height, Light light) {
        using namespace Gdiplus;
        if (!image.GetWidth()) return;
        Bitmap canvas(width, height, PixelFormat32bppRGB);
        {
            Graphics g(&canvas);
            g.SetInterpolationMode(InterpolationModeHighQualityBilinear);
            g.SetPixelOffsetMode(PixelOffsetModeHalf);
            const float scale = std::max(float(width)/image.GetWidth(), float(height)/image.GetHeight());
            const float w=image.GetWidth()*scale, h=image.GetHeight()*scale;
            g.DrawImage(&image,RectF((width-w)/2,(height-h)/2,w,h));
            const auto tint = [&](int x, int y, int w, int h, bool horizontal, BYTE a, BYTE b) {
                LinearGradientBrush grad(Point(x,y),Point(horizontal ? x+w : x,horizontal ? y : y+h),
                                         Color(a,10,24,40), Color(b,10,24,40));
                g.FillRectangle(&grad,x,y,w,h);
            };
            if (light == Light::Reading) tint(0,0,width,height,false,216,196);
            if (light == Light::Campus) {
                tint(0,0,520,height,true,155,0);
                tint(0,height-126,width,126,false,0,244);
            }
            if (light == Light::Title) {
                tint(0,0,710,height,true,252,0);
                tint(0,0,500,height,true,199,0);
                tint(0,height-125,width,125,false,0,140);
            }
        }
        HBITMAP frame=nullptr;
        if (canvas.GetHBITMAP(Color(0,0,0),&frame)==Ok) frames_[key]=frame;
    }

    ULONG_PTR token_=0;
    HDC source_=nullptr;
    std::unique_ptr<Gdiplus::Bitmap> logo_;
    std::map<std::string,HBITMAP> frames_;
};
