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
            Gdiplus::Bitmap canvas(width,height,PixelFormat32bppRGB);
            {
                Gdiplus::Graphics g(&canvas);
                g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBilinear);
                const float scale = std::max(float(width)/image.GetWidth(),float(height)/image.GetHeight());
                const float w=image.GetWidth()*scale, h=image.GetHeight()*scale;
                g.DrawImage(&image,Gdiplus::RectF((width-w)/2,(height-h)/2,w,h));
                Gdiplus::LinearGradientBrush shade(Gdiplus::Point(0,0),Gdiplus::Point(0,height),
                    Gdiplus::Color(211,8,13,24),Gdiplus::Color(115,8,13,24));
                g.FillRectangle(&shade,0,0,width,height);
            }
            HBITMAP frame=nullptr;
            if (canvas.GetHBITMAP(Gdiplus::Color(0,0,0),&frame)==Gdiplus::Ok) frames_[id]=frame;
        }
    }
    bool draw(HDC dc, const std::string& id, int width, int height) const {
        auto it=frames_.find(id);
        if (!source_ || it==frames_.end()) return false;
        auto old=SelectObject(source_,it->second);
        bool ok=BitBlt(dc,0,0,width,height,source_,0,0,SRCCOPY)!=FALSE;
        SelectObject(source_,old);
        return ok;
    }
    void drawLogo(HDC dc, int right, int top) const {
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
    ULONG_PTR token_=0;
    HDC source_=nullptr;
    std::unique_ptr<Gdiplus::Bitmap> logo_;
    std::map<std::string,HBITMAP> frames_;
};
