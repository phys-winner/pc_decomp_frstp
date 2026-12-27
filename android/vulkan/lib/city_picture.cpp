/* The still city: while the game thread leaves the 3D view out of the frames (android/host/city_reuse.h), the interface is drawn
 * over the last finished picture of it.
 *
 * Frame order: the 3D view, its tone map into the target T (the picture that is presented later), outline mask, dilate and
 * composite into T; then the interface, which first blurs T for its panels and then draws into T.  T therefore holds the bare
 * city only between the two, and other targets of the 3D view are scratch of the interface: the picture is copied there, once
 * for every still state (fp_city_share::want).  A frame without a tone map gets it back before anything reads T or draws into
 * it.  A screen that covers everything clears T first and needs nothing. */
#include <algorithm>
#include <cstdlib>
#include <vector>
#include "context.h"
#include "formats.h"
#include "rdvk.h"

namespace rdvk {
namespace {
uint32_t missed_logged = 0;
/* Did the game thread leave the city out of the very frame that is drawn now? */
bool left_out(const fp_city_share* share) {
    uint32_t done = rd32(FP_CITY_FRAME_DONE);
    return FP_CITY_LOAD(share->left_out[done & 15]) == done + 1;
}
bool pixels(Texture* t, std::vector<uint32_t>& out) {
    d3d::TEXTURE2D_DESC desc{t->width, t->height, 1, 1, t->dxgi, {1, 0}, d3d::USAGE_STAGING, 0, d3d::CPU_ACCESS_READ, 0};
    Texture* staging = nullptr;
    if (create_texture(2, &desc, nullptr, &staging) != d3d::HR_S_OK) return false;
    g_ctx.copy_resource(staging, t);
    d3d::MAPPED_SUBRESOURCE mapped{};
    bool ok = g_ctx.map(staging, 0, d3d::MAP_READ, 0, &mapped) == d3d::HR_S_OK;
    if (ok) {
        out.resize(size_t(t->width) * t->height);
        for (uint32_t y = 0; y < t->height; ++y)
            memcpy(&out[size_t(y) * t->width], reinterpret_cast<const uint8_t*>(mapped.pData) + size_t(y) * mapped.RowPitch, size_t(t->width) * 4);
        g_ctx.unmap(staging, 0);
    }
    release(staging);
    return ok;
}
}  // namespace

/* Debug only: the city of this frame against the kept picture. */
void Context::city_audit(Texture* t) {
    static std::vector<uint32_t> kept, drawn;
    static uint32_t number = 0;
    city_audit_ = false;
    if (format(t->dxgi).bytes != 4) return;
    if (number != host->city->kept || kept.size() != size_t(t->width) * t->height) {
        if (!pixels(city_picture_, kept)) return;
        number = host->city->kept;
    }
    if (!pixels(t, drawn)) return;
    uint32_t count = 0, top = 0, x0 = t->width, y0 = t->height, x1 = 0, y1 = 0;
    uint64_t sum = 0;
    for (uint32_t y = 0, i = 0; y < t->height; ++y)
        for (uint32_t x = 0; x < t->width; ++x, ++i) {
            uint32_t a = kept[i], b = drawn[i], worst = 0;
            if (a == b) continue;
            for (uint32_t s = 0; s < 24; s += 8) worst = std::max(worst, uint32_t(std::abs(int(a >> s & 255) - int(b >> s & 255))));
            sum += worst; top = std::max(top, worst);
            if (worst > 24) { ++count; x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); }
        }
    log("RDVK_CITY audit engine=%u picture=%u px=%u max=%u sum=%llu box=%u,%u-%u,%u", rd32(FP_CITY_FRAME_DONE), number, count, top,
        (unsigned long long)sum, count ? x0 : 0u, count ? y0 : 0u, x1, y1);
}

void Context::city_frame() {
    fp_city_share* share = host->city;
    if (!share) return;
    if (!city_target_ && !city_done_ && city_expected_) {
        FP_CITY_STORE(share->missed, share->missed + 1);
        if (missed_logged++ < 20) log("RDVK_CITY missed frame=%llu picture=%u", (unsigned long long)frames, share->kept);
    }
    FP_CITY_STORE(share->presented, share->presented + 1);
    city_target_ = nullptr;
    city_done_ = city_expected_ = false;
    city_watch_ = city_picture_;
    if (city_watch_ && !(share->presented & 63u)) city_log_ = property("debug.fp.city_reuse") == "2";
}

void Context::city_scene() {
    fp_city_share* share = host->city;
    Texture* t = share && rtv_[0] ? rtv_[0]->texture : nullptr;
    if (!t || left_out(share)) return;   /* without a city there is nothing to take a picture of */
    if ( (city_target_ && uint64_t(t->width) * t->height < uint64_t(city_target_->width) * city_target_->height)) return;
    if (city_target_ && city_done_) FP_CITY_STORE(share->kept, 0u);   /* a second view after the picture was taken */
    city_target_ = t;
    uint32_t want = FP_CITY_LOAD(share->want);
    city_watch_ = want && (want != share->kept || city_of_ != t);
    uint32_t done = rd32(FP_CITY_FRAME_DONE);
    city_audit_ = !city_watch_ && city_of_ == t && FP_CITY_LOAD(share->audit_frame[done & 15]) == done + 1 && share->kept &&
                  FP_CITY_LOAD(share->audit_picture[done & 15]) == share->kept;
    if (city_first_ && city_log_ && city_of_ == t && share->kept) {   /* the first city after a rest, against the picture shown until now */
        log("RDVK_CITY first engine=%u", done);
        city_audit_ = true;
    }
    city_first_ = false;
    city_watch_ |= city_audit_;
}

void Context::city_cleared(const Texture* t) {
    if (t != (city_target_ ? city_target_ : city_of_)) return;
    city_watch_ = false;
    city_done_ = true;
}

void Context::city_forget(const Object* o) {
    if (o == city_target_) { city_target_ = nullptr; city_watch_ = false; }
    if (o != city_of_) return;
    city_of_ = nullptr;
    if (host->city) FP_CITY_STORE(host->city->kept, 0u);
}

void Context::city_before_draw() {
    fp_city_share* share = host->city;
    Texture* t = city_target_ ? city_target_ : city_of_;
    if (!city_target_) {
        if (!left_out(share)) return;
        city_expected_ = true;   /* counted as missed when the picture is gone with its target */
    }
    if (!t) { city_watch_ = false; return; }
    const Shader* ps = shader_[PS];
    bool writes = rtv_[0] && rtv_[0]->texture == t, reads = false;
    if (ps)
        for (const Shader::BindingInfo& b : ps->bindings)
            if (b.space == 2 && b.type == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE && b.slot < MAX_SRV && stage_[PS].srv[b.slot] &&
                stage_[PS].srv[b.slot]->texture == t) reads = true;
    if (!writes && !reads) return;
    if (!city_target_) {
        city_watch_ = false;
        city_done_ = true;
        copy_resource(t, city_picture_);
        city_first_ = true;
        FP_CITY_STORE(share->restored, share->restored + 1);
        return;
    }
    /* The tone map itself and the outlines; not the photo mode, which blends with the tone map's shader. */
    bool effect = ps && ps->role == ROLE_TONEMAP && blend_ && blend_->desc.RenderTarget[0].BlendEnable;
    if (ps && ps->role != ROLE_NONE && !effect) return;
    city_watch_ = false;
    /* The interface begins with the blur: T read into a smaller target.  Anything else, a draw into T above all, may be a late
     * step of the 3D view (the engine has one for objects without screen effects): no picture, the city stays drawn. */
    bool interface = !writes && rtv_[0] && !dsv_ && rtv_[0]->width < t->width;
    if (!interface || t->mips != 1 || t->layers != 1 || t->samples != 1) {
        city_audit_ = false;
        static const Shader* logged = nullptr;
        if (logged != ps) log("RDVK_CITY no picture: ps=%s writes=%d reads=%d depth=%d", ps ? ps->name : "-", int(writes), int(reads), int(dsv_ != nullptr));
        logged = ps;
        return;
    }
    if (city_audit_) { city_audit(t); return; }
    if (city_picture_ && (city_picture_->width != t->width || city_picture_->height != t->height || city_picture_->dxgi != t->dxgi)) {
        release(city_picture_);
        city_picture_ = nullptr;
    }
    if (!city_picture_) {
        d3d::TEXTURE2D_DESC desc{t->width, t->height, 1, 1, t->dxgi, {1, 0}, d3d::USAGE_DEFAULT, t->bind, 0, 0};
        if (create_texture(2, &desc, nullptr, &city_picture_) != d3d::HR_S_OK) { city_picture_ = nullptr; return; }
        log("RDVK_CITY picture %ux%u format=%u", t->width, t->height, t->dxgi);
    }
    uint32_t number = FP_CITY_LOAD(share->want);
    if (!number) return;
    copy_resource(city_picture_, t);
    transition(city_picture_, VkImageSubresourceRange{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    city_of_ = t;
    city_done_ = true;
    FP_CITY_STORE(share->kept, number);
}
}  // namespace rdvk
