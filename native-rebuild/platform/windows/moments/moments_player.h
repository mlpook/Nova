#pragma once
#include "platform/windows/widget_ui/widget_canvas.h"
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
namespace lume::platform::windows {
// By extension: what the 时光 widget can show.
bool MomentsIsVideo(const std::wstring& path);
bool MomentsIsPhoto(const std::wstring& path);
inline bool MomentsSupported(const std::wstring& path){return MomentsIsVideo(path)||MomentsIsPhoto(path);}
// Fills width x height from a frame of 32-bit BGRX pixels so that the frame
// covers it, centred, the overflow cut off. stride is in bytes and may be
// negative (rows then run upwards from `source`). rotation: 0, 90, 180 or 270
// degrees the frame is to be turned clockwise to stand upright. Opaque.
WidgetBitmap MomentsCover(const std::uint8_t* source,unsigned sourceWidth,unsigned sourceHeight,long stride,int rotation,
                          unsigned width,unsigned height);
// Fades the four corners out to a rounded rectangle of this radius in pixels.
void MomentsRoundCorners(WidgetBitmap&,float radius);
// Shows one file at a time on a thread of its own: a photo is decoded once
// (its EXIF orientation applied) and cut to size; a video plays without sound
// and starts again when it ends. The result is a bitmap of exactly the asked
// size with rounded corners, ready for WidgetCanvas::ImageFrame.
class MomentsPlayer final {
public:
    // ready: called on the player's thread whenever Frame(), Failed() or
    // Plays() has something new; it must only post a message.
    explicit MomentsPlayer(std::function<void()> ready);
    ~MomentsPlayer();
    MomentsPlayer(const MomentsPlayer&)=delete;
    MomentsPlayer& operator=(const MomentsPlayer&)=delete;
    // The same path with another size or radius keeps a video where it is.
    void Show(std::wstring path,unsigned width,unsigned height,float radius);
    // Nothing is shown or decoded any more; Frame() is empty.
    void Stop();
    std::shared_ptr<const WidgetBitmap> Frame()const;
    // The file being shown could not be opened or decoded.
    bool Failed()const;
    // How often the video being shown has reached its end; 0 for a photo.
    unsigned Plays()const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
