#pragma once
#include <gdiplus.h>
#include <filesystem>
#include <map>
#include <string>
#pragma comment(lib, "gdiplus.lib")

// Decode each location once. The ordinary GDI frame only needs one blit per repaint.
class SceneTextures {
public:
    void load(const std::filesystem::path& directory, int width, int height) {
        Gdiplus::GdiplusStartupInput options;
        if (Gdiplus::GdiplusStartup(&token_, &options, nullptr) != Gdiplus::Ok) return;
        source_ = CreateCompatibleDC(nullptr);
        for (const auto* id : {"dorm", "canteen", "store", "library", "westgate", "club"})
            loadFrame(directory / (std::string(id) + ".png"), id, width, height);

        // 标题页单独预合成校徽，校园场景保留各自的背景。
        const auto logoPath = directory.parent_path() / "branding" / "shu_logo.png";
        Gdiplus::Bitmap logo(logoPath.c_str());
        if (logo.GetLastStatus() == Gdiplus::Ok && logo.GetWidth() && logo.GetHeight())
            loadFrame(directory / "westgate.png", "title", width, height, &logo);
    }
    bool draw(HDC dc, const std::string& id, int width, int height) const {
        auto it=frames_.find(id);
        if (!source_ || it==frames_.end()) return false;
        auto old=SelectObject(source_,it->second);
        bool ok=BitBlt(dc,0,0,width,height,source_,0,0,SRCCOPY)!=FALSE;
        SelectObject(source_,old);
        return ok;
    }
    ~SceneTextures() {
        if (source_) DeleteDC(source_);
        for (const auto& frame : frames_) DeleteObject(frame.second);
        if (token_) Gdiplus::GdiplusShutdown(token_);
    }
private:
    void loadFrame(const std::filesystem::path& path, const std::string& id,
                   int width, int height, Gdiplus::Bitmap* logo = nullptr) {
        Gdiplus::Bitmap image(path.c_str());
        if (image.GetLastStatus() != Gdiplus::Ok || !image.GetHeight()) return;
        Gdiplus::Bitmap canvas(width, height, PixelFormat32bppRGB);
        {
            Gdiplus::Graphics graphics(&canvas);
            graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBilinear);
            const float scale = std::max(float(width) / image.GetWidth(), float(height) / image.GetHeight());
            const float w = image.GetWidth() * scale, h = image.GetHeight() * scale;
            graphics.DrawImage(&image, Gdiplus::RectF((width - w) / 2, (height - h) / 2, w, h));
            Gdiplus::LinearGradientBrush shade(Gdiplus::Point(0, 0), Gdiplus::Point(0, height),
                Gdiplus::Color(211, 8, 13, 24), Gdiplus::Color(115, 8, 13, 24));
            graphics.FillRectangle(&shade, 0, 0, width, height);
            if (logo) {
                const float logoWidth = 152.0f * logo->GetWidth() / logo->GetHeight();
                const Gdiplus::RectF bounds(width - 70.0f - logoWidth, 215.0f, logoWidth, 152.0f);
                Gdiplus::SolidBrush backing(Gdiplus::Color(142, 221, 228, 237));
                graphics.FillEllipse(&backing, bounds.X - 12, bounds.Y - 10, bounds.Width + 24, bounds.Height + 20);
                Gdiplus::ColorMatrix alpha = {{{1, 0, 0, 0, 0}, {0, 1, 0, 0, 0},
                    {0, 0, 1, 0, 0}, {0, 0, 0, 0.92f, 0}, {0, 0, 0, 0, 1}}};
                Gdiplus::ImageAttributes style;
                style.SetColorMatrix(&alpha);
                graphics.DrawImage(logo, bounds, 0, 0, float(logo->GetWidth()),
                                   float(logo->GetHeight()), Gdiplus::UnitPixel, &style);
            }
        }
        HBITMAP frame = nullptr;
        if (canvas.GetHBITMAP(Gdiplus::Color(0, 0, 0), &frame) == Gdiplus::Ok) frames_[id] = frame;
    }

    ULONG_PTR token_=0;
    HDC source_=nullptr;
    std::map<std::string,HBITMAP> frames_;
};
