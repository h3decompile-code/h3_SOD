// CSprite's drawing entry points (h3/ui/sprite.h, GOG only): the image's CSprite::Draw, DrawCreature, DrawAdvObj,
// DrawPointer, DrawInterface, DrawTile and DrawHero on its own loaded DEFs against the port's wrappers over the ported
// decoders, for random frames of random DEFs into random destinations.
#include <algorithm>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/ui_stand.h"
#include "h3/res/loader.h"
#include "h3/res/lodset.h"
#include "h3/ui/sprite.h"
#include "test.h"

using namespace h3::ui;
namespace res = h3::res;

namespace {
namespace g {  // GOG addresses
constexpr uint32_t kDraw = 0x47bcf0, kDrawCreature = 0x47bd60, kDrawAdvObj = 0x47bdc0, kDrawPointer = 0x47beb0;
constexpr uint32_t kDrawInterface = 0x47bf00, kDrawTile = 0x47bf50, kDrawHero = 0x47c080;
}  // namespace g

bool AllFramesValid(const res::Def& d) {
    for (const auto& grp : d.groups)
        for (const res::DefFrame* f : grp.frames)
            if (!f || !res::ValidateDefFrame(*f)) return false;
    return true;
}

int Between(std::mt19937& rng, int lo, int hi) { return lo + int(rng() % uint32_t(hi - lo + 1)); }

}  // namespace

TEST(Diff_UiSprites) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    res::LodSet set;
    const std::string dataDir = test::OriginalDir() + "/Data";
    set.Open(dataDir);
    if (!set.Lod(1).IsOpen()) SKIP("no game data");
    ref::InitRefLods(dataDir);
    ref::InitRefResourceManager();
    ref::SetRefMode(3);
    res::ResourceCache cache;
    res::ResourceContext ctx;
    ctx.cache = &cache;
    ctx.lods = &set;
    ctx.mode = 3;
    const res::PixelFormat fmt = res::PixelFormat::Rgb565();
    uistand::PrepareImageDecoders();
    const res::BlendMasks blend = res::BlendMasks::FromFormat(fmt);

    std::vector<std::string> names;
    for (const auto& e : set.Lod(1).Entries()) {
        std::string n(e.name, strnlen(e.name, 16));
        if (n.size() > 4 && (n.substr(n.size() - 4) == ".def" || n.substr(n.size() - 4) == ".DEF")) names.push_back(n);
    }
    std::mt19937 rng(4421);
    std::shuffle(names.begin(), names.end(), rng);
    names.resize(std::min<size_t>(names.size(), size_t(test::Cases(800))));

    int bad = 0, draws = 0, defs = 0;
    for (const std::string& name : names) {
        if (bad >= 8) break;
        res::Def* d = res::LoadDef(ctx, name.c_str());
        if (!d) continue;
        if (!AllFramesValid(*d)) {
            cache.Release(d);
            continue;
        }
        void* rd = ref::CallFast<void*>(ref::Addr{0x55c9c0, 0}, name.c_str());
        ++defs;
        for (int k = 0; k < 6 && bad < 8; ++k) {
            std::vector<int> seqs;
            for (int q = 0; q < int(d->groups.size()); ++q)
                if (SpriteFrames(*d, q) > 0) seqs.push_back(q);
            if (seqs.empty()) break;
            const int seq = seqs[rng() % seqs.size()];
            const int frame = int(rng() % uint32_t(SpriteFrames(*d, seq)));
            const int dw = Between(rng, 1, 300), dh = Between(rng, 1, 300);
            const int pitch = dw * 2 + 2 * int(rng() % 3);
            std::vector<uint16_t> base(size_t(pitch / 2) * dh);
            for (auto& p : base) p = uint16_t(rng());
            std::vector<uint16_t> theirs = base, mine = base;
            Bitmap16 mb;
            mb.Reference(dw, dh, pitch, mine.data());
            const int fw = int(d->width), fh = int(d->height);
            const int sx = Between(rng, 0, std::max(0, fw - 1)), sy = Between(rng, 0, std::max(0, fh - 1));
            const int sw = Between(rng, 0, fw - sx), sh = Between(rng, 0, fh - sy);
            const int dx = Between(rng, -fw, dw), dy = Between(rng, -fh, dh);
            const bool hflip = rng() % 3 == 0, vflip = rng() % 3 == 0;
            const int which = int(rng() % 7);
            const uint16_t color = rng() % 2 ? uint16_t(rng()) : 0;
            void* buf = theirs.data();
            // Wrappers that use sequence 0 get frames of sequence 0.
            const bool seq0 = which == 2 || which == 3 || which == 4 || which == 5;
            const int f0 = SpriteFrames(*d, 0) > 0 ? int(rng() % uint32_t(SpriteFrames(*d, 0))) : -1;
            if (seq0 && f0 < 0) continue;
            switch (which) {
            case 0:
                ref::CallThis<void>(g::kDraw, rd, seq, frame, sx, sy, sw, sh, buf, dx, dy, dw, dh, pitch, int(hflip),
                                    int(vflip));
                SpriteDraw(*d, blend, seq, frame, sx, sy, sw, sh, mb, dx, dy, hflip, vflip);
                break;
            case 1:
                ref::CallThis<void>(g::kDrawCreature, rd, seq, frame, sx, sy, sw, sh, buf, dx, dy, dw, dh, pitch,
                                    int(hflip), int(color));
                SpriteDrawCreature(*d, blend, seq, frame, sx, sy, sw, sh, mb, dx, dy, hflip, color);
                break;
            case 2:
                ref::CallThis<void>(g::kDrawAdvObj, rd, f0, sx, sy, sw, sh, buf, dx, dy, dw, dh, pitch, int(hflip));
                SpriteDrawAdvObj(*d, blend, f0, sx, sy, sw, sh, mb, dx, dy, hflip);
                break;
            case 3: {
                // The pointer frame is drawn whole: it must fit in the destination's rows the decoder reads.
                ref::CallThis<void>(g::kDrawPointer, rd, f0, buf, dx, dy, dw, dh, pitch, int(hflip));
                SpriteDrawPointer(*d, blend, f0, mb, dx, dy, hflip);
                break;
            }
            case 4:
                ref::CallThis<void>(g::kDrawInterface, rd, f0, sx, sy, sw, sh, buf, dx, dy, dw, dh, pitch, int(hflip));
                SpriteDrawInterface(*d, blend, f0, sx, sy, sw, sh, mb, dx, dy, hflip);
                break;
            case 5:
                ref::CallThis<void>(g::kDrawTile, rd, f0, sx, sy, sw, sh, buf, dx, dy, dw, dh, pitch, int(hflip),
                                    int(vflip));
                SpriteDrawTile(*d, blend, f0, sx, sy, sw, sh, mb, dx, dy, hflip, vflip);
                break;
            case 6:
                ref::CallThis<void>(g::kDrawHero, rd, seq, frame, sx, sy, sw, sh, buf, dx, dy, dw, dh, pitch, int(hflip));
                SpriteDrawHero(*d, blend, seq, frame, sx, sy, sw, sh, mb, dx, dy, hflip);
                break;
            }
            ++draws;
            if (theirs != mine && bad++ < 8) {
                {  // the image's frame and palette against the port's
                    const int dseq = which >= 2 && which <= 5 ? 0 : seq, dfr = which >= 2 && which <= 5 ? f0 : frame;
                    const uint8_t* rs = reinterpret_cast<const uint8_t*>(rd);
                    const uint32_t sarr = *reinterpret_cast<const uint32_t*>(rs + 0x1c);
                    const uint32_t sq = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(sarr + 4 * dseq));
                    const uint32_t farr = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(sq + 8));
                    const uint32_t fr = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(farr + 4 * dfr));
                    const int32_t* fi = reinterpret_cast<const int32_t*>(static_cast<uintptr_t>(fr + 0x1c));
                    const res::DefFrame* mf = SpriteFrame(*d, dseq, dfr);
                    std::printf("    image frame: size %d enc %d %dx%d crop %dx%d at %d,%d pitch %d; port: size %u comp %d "
                                "%dx%d crop %dx%d at %d,%d; frames %d vs %zu\n",
                                fi[0], fi[2], fi[3], fi[4], fi[5], fi[6], fi[7], fi[8], fi[9], mf->rawDataSize, mf->comp,
                                mf->fullW, mf->fullH, mf->frameW, mf->frameH, mf->left, mf->top,
                                *reinterpret_cast<const int32_t*>(static_cast<uintptr_t>(sq)), d->groups[dseq].frames.size());
                    const uint32_t pal = *reinterpret_cast<const uint32_t*>(rs + 0x20);
                    const uint16_t* rp = reinterpret_cast<const uint16_t*>(static_cast<uintptr_t>(pal + 0x1c));
                    int pd = -1;
                    for (int q = 0; q < 256 && pd < 0; ++q)
                        if (rp[q] != d->pal16[q]) pd = q;
                    size_t q = 0;
                    while (theirs[q] == mine[q]) ++q;
                    if (which == 4) {  // the frame decoder called directly on both sides
                        std::vector<uint16_t> t2 = base, m2 = base;
                        ref::CallThis<void>(0x47c570, reinterpret_cast<void*>(static_cast<uintptr_t>(fr)), sx, sy, sw, sh,
                                            static_cast<void*>(t2.data()), dx, dy, dw, dh, pitch,
                                            reinterpret_cast<void*>(static_cast<uintptr_t>(
                                                *reinterpret_cast<const uint32_t*>(rs + 0x20))),
                                            int(hflip), 1);
                        res::DefBlit bb;
                        bb.sx = sx; bb.sy = sy; bb.sw = sw; bb.sh = sh;
                        bb.dst = reinterpret_cast<uint8_t*>(m2.data());
                        bb.dx = dx; bb.dy = dy; bb.dW = dw; bb.dH = dh; bb.pitch = pitch;
                        res::DefDrawToPcx16(*mf, bb, d->pal16, blend, hflip, true);
                        std::printf("    direct: image %s wrapper, port %s wrapper\n", t2 == theirs ? "==" : "!=",
                                    m2 == mine ? "==" : "!=");
                        const int row = sy - mf->top;
                        if (mf->comp == 1 && row >= 0 && row < mf->frameH) {
                            uint32_t off;
                            std::memcpy(&off, mf->data.data() + 4 * row, 4);
                            std::printf("    row %d at %u:", row, off);
                            for (uint32_t z = off; z < off + 16 && z < mf->data.size(); ++z) std::printf(" %02x", mf->data[z]);
                            std::printf("\n    pal16[0..3] %04x %04x %04x %04x; runcode byte %02x\n", d->pal16[0],
                                        d->pal16[1], d->pal16[2], d->pal16[3], *reinterpret_cast<const uint8_t*>(0x69689c));
                        }
                    }
                    std::printf("    src (%d,%d %dx%d) dst (%d,%d) in %dx%d pitch %d hflip %d vflip %d; pixel (%d,%d) base %u\n",
                                sx, sy, sw, sh, dx, dy, dw, dh, pitch, int(hflip), int(vflip), int(q % (pitch / 2)),
                                int(q / (pitch / 2)), base[q]);
                    std::printf("    palette first difference %d; frame data %s; frame name '%s' vs '%s'\n", pd,
                                std::memcmp(reinterpret_cast<const void*>(static_cast<uintptr_t>(
                                                *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(fr + 0x44)))),
                                            mf->data.data(), mf->data.size()) == 0
                                    ? "equal"
                                    : "differs",
                                reinterpret_cast<const char*>(static_cast<uintptr_t>(fr + 4)), mf->Name());
                }
                size_t i = 0;
                while (theirs[i] == mine[i]) ++i;
                test::Fail(__FILE__, __LINE__,
                           name + " type " + std::to_string(d->Type()) + " wrapper " + std::to_string(which) + " seq " +
                               std::to_string(seq) + " frame " + std::to_string(which >= 2 && which <= 5 ? f0 : frame) +
                               " comp " +
                               std::to_string(SpriteFrame(*d, which >= 2 && which <= 5 ? 0 : seq,
                                                          which >= 2 && which <= 5 ? f0 : frame)
                                                  ->comp) +
                               ": pixel " + std::to_string(i) + " " + std::to_string(theirs[i]) + " vs " +
                               std::to_string(mine[i]));
            }
        }
        // Release the image's DEF (vtable slot 1: the resource manager's dereference).
        const uint32_t vt = *reinterpret_cast<uint32_t*>(rd);
        ref::CallThis<void>(*reinterpret_cast<uint32_t*>(static_cast<uintptr_t>(vt + 4)), rd);
        cache.Release(d);
    }
    std::printf("  %d DEFs, %d draws\n", defs, draws);
}
