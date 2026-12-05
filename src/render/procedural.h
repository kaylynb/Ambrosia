#pragma once

#include "core/gc.h"
#include "engine/resources.h"

#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace dx {
    struct ProceduralState;

    // With steady frame timing, animated textures change as they did in the original game
    // running at this many frames per second.
    constexpr float steadyTextureRate = 30.0f;
    // The most of those frames one real frame catches up on; a longer stall drops the rest.
    constexpr int steadyCatchUp = 8;

    // A texture's MaxFrameRate, 0 for a step every frame, and MinFrameRate.
    struct TextureRate {
        float max = 0;
        float min = 0;
    };

    TextureRate textureRate(UTexture* texture);

    // When an animated texture steps.
    struct TextureClock {
        // The steps to take now that delta seconds have passed. With a frameRate of 0 this is the
        // original's rule, at most one step a call; above 0 that rule runs frameRate times a
        // second instead, however often this is called.
        int advance(const TextureRate& rate, float delta, float frameRate);

        float accumulator = 0;
        float frameTime = 0;

    private:
        bool frame(const TextureRate& rate, float delta);
    };

    class ProceduralTextures {
    public:
        ProceduralTextures();
        ~ProceduralTextures();
        ProceduralTextures(const ProceduralTextures&) = delete;
        ProceduralTextures& operator=(const ProceduralTextures&) = delete;

        static bool isProcedural(UTexture* texture);
        bool update(UTexture* texture, double time, std::vector<uint8_t>& rgba, uint32_t& width, uint32_t& height);
        void clear();
        void reset(UTexture* texture);
        // A rate above 0 steps textures as at that many frames per second (TextureClock).
        void setConstantRate(float rate);
        // Drops the state of a texture that is collected, or whose palette is. Its owner, the
        // texture cache, passes this on.
        void objectsReleased(const gc::ReleasedSet& released);
        bool holds(const UObject* object) const;

    private:
        std::unordered_map<UTexture*, std::unique_ptr<ProceduralState>> states;
        float constantRate = 0;
    };
}
