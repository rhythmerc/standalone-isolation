#pragma once

// The player's hands from the game's own mesh of them (FP_ARMS: two hands to the wrist, bent by the player's skeleton), put
// where the headset's controllers are. The joints are found from the mesh at rest: docs/RENDERER.md, "Hands".

#include "formats/level.h"
#include "render/math3d.h"

#include <vector>

namespace iso {

namespace gr = gt3r::render;

// Where a hand is to be, in the game's world: its middle (the grip of a controller in it), the way its knuckles point, the
// thumb's side; and how far each finger is bent, each of its joints from the root, 0..1 (a fist): thumb, index, middle, ring, little. across: how
// far the thumb is swung before the palm, 0..1.
struct HandPose {
    bool is = false;
    gr::Vec3 at, ahead, thumb;
    float bent[5][3] = {};
    float across = 0;
    float size = 1; // times the mesh's own, about `at`
    void bend(int finger, float by) { for (float& b : bent[finger]) b = by; }
};

class HandRig {
public:
    static constexpr int kBones = 69; // of the player's skeleton, in every dress of hers

    // True: the mesh is of the hands alone (or on one: a watch), nothing of it bent by other bones.
    static bool of_hands(const Mesh& mesh);
    // True: of the arms alone, from the elbow to the wrist.
    static bool of_arms(const Mesh& mesh);
    // The arms cut straight across a little behind the wrist (kCut behind the grip), what is left moving with the hand; and what closes the
    // cuts, to be drawn black: one looks into nothing.
    static constexpr float kCut = 0.125f;
    Mesh cut(const Mesh& arms, Mesh& closing) const;
    // What closes a glove so far behind the grip, black too: its cuff is wide, and one would look through it. Empty: it does not reach so far.
    static constexpr float kCuff = 0.075f;
    Mesh close(const Mesh& glove) const;
    // From the mesh with all the fingers; false: it has not got them.
    bool measure(const Mesh& mesh);
    bool ready() const { return ready_; }

    // The skeleton's bones for both hands (0: the left), three rows of four each, from the mesh at rest to the world: kBones * 12
    // numbers. A hand that is not there is drawn together in a point.
    void pose(const HandPose (&hands)[2], float* out) const;

    struct Hand {
        gr::Vec3 middle, ahead, thumb, palm; // at rest: where a grip is held, and three ways at right angles; palm: out of it
        gr::Vec3 joints[5][3];               // a finger's, from its root: thumb, index, middle, ring, little
        gr::Vec3 tips[5];
        float flesh[5][3];                   // how thick each finger is about its bones there: a radius
        float skin;                          // how far out of the palm, from `middle`, its skin is (below 0: behind it)
    };
    const Hand& at_rest(int hand) const { return hands_[hand]; }

    // Where the joints and the tips are with the fingers bent so, the hand itself at rest.
    struct Fingers { gr::Vec3 at[5][4]; };
    static constexpr float kMostBent = 1.5f; // of the root joints: a hand can close them farther than a fist does
    Fingers fingers(int hand, const float (&bent)[5][3], float across) const;

    // Where the end of a finger is in the world, of a hand held so (`size` times the mesh's own) with that finger stretched out.
    gr::Vec3 tip(int hand, const HandPose& held, int finger) const;

private:
    Hand hands_[2];
    bool ready_ = false;
};

} // namespace iso
