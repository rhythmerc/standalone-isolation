#pragma once

// Draws a level: its solid, cut-out and blended surfaces, instanced, lit by its lights through a grid of cells over the
// world that is made once (the lights stand still) and serves both eyes. docs/RENDERER.md.

#include "formats/level.h"
#include "formats/materials.h"
#include "formats/lights.h"
#include "formats/rooms.h"
#include "render/steady_clock.h"
#include "render/bounce_light.h"
#include "render/lenses.h"
#include "render/moving_parts.h"
#include "render/temporal.h"
#include "render/effects.h"
#include "render/flare_fire.h"
#include "render/gpu_context.h"
#include "render/hand_rig.h"
#include "render/watch_face.h"
#include "render/math3d.h"
#include "render/occlusion.h"
#include "render/shadow_maps.h"
#include "scene/live.h"

#include <tuple>
#include <string>
#include <set>
#include <deque>
#include <map>
#include <functional>
#include <unordered_map>

namespace iso {

namespace gr = gt3r::render;
using gr::Lenses;

using Views = gr::EyeViews; // (of the game's world)

enum class Reflections { Off, AsGame, InRoom }; // the rooms' cubes: none, as if far away (the game's way), as if on the room's walls
struct Look { float exposure = 5.6f, ambient = 0.02f; bool graded = true; bool srgb_target = false, albedo = false, depth_in_alpha = false; float bias = 0; Reflections reflections = Reflections::InRoom; float bounce = 1, bounce_ambient = 0, cue = 0, calls = 0, glow = 0.2f; }; // (exposure: render/grade.h's Exposure; graded: the game's curve and colours, else a plain curve; glow: how much what is to be used or taken glows now; depth_in_alpha, bias: temporal.h's; bounce: how strong the light that goes round is, 0 none; the ambient beside it)

// forms: so many of the leaner forms of the surfaces' shader are used where they do (LevelRenderer::kLean), for the same picture (not timed on the Quest yet).
struct Culling { bool occlusion = true, lods = true, faces = true; float lod_scale = 1; float smallest = 0.002f; int lamps = 48; int forms = 0; }; // smallest: a thing's radius, of how far off it is, that is still drawn (that: about a pixel or two); lamps: that light a cell of the grid

struct LiveStats { size_t followed = 0, lights = 0, figures = 0, swapped = 0, strangers[16] = {}; double light_ms = 0; size_t shadowed = 0, maps = 0, casters = 0; double shadow_ms = 0; }; // the game's objects that are placements of the level; `figures`: characters' parts; by type, those that are neither

// What the game shows and we do not draw (render/missing.cpp): of one kind of shader, or with no place in the level.
struct Missing {
    enum State { New, ToDo, Settled }; // nobody has looked at it; it is to be drawn one day; it is left out for good
    State state = New;
    int family = 0;               // -1: its material is not one of the level's own
    const char* what = "";        // the family's name and what is known of it
    bool placeless = false;       // the game made it as it went, and there was no place left for it: always New
    std::map<uint64_t, std::unordered_map<uint64_t, gr::Vec3>> features; // of its shaders, and the objects with each
    std::map<std::string, int> models; // whose they are, and how many of each
    std::unordered_map<uint64_t, gr::Vec3> at; // each object: where it was last
    float nearest = 1e9f;         // it was to the eyes, metres: missing_near
};

struct DrawStats { size_t batches = 0, instances = 0, triangles = 0, lean = 0, changes = 0; double cull_ms = 0; };

class LevelRenderer {
public:
    // Reads and uploads the level; throws what it cannot read. `samples`, `views`: the passes it will draw in.
    LevelRenderer(gr::GpuContext& gpu, const std::filesystem::path& level_folder, SDL_GPUTextureFormat color, SDL_GPUTextureFormat depth, SDL_GPUSampleCount samples, int views, bool foveated = false, bool live = false, const ShadowOptions& shadows = {});
    ~LevelRenderer();
    LevelRenderer(const LevelRenderer&) = delete;
    LevelRenderer& operator=(const LevelRenderer&) = delete;

    // `live`: nothing is shown until the running game says what is, frame after frame (scene/live.h).
    void follow(const LiveFrame& frame, const LiveLists& lists);
    // What follow() was shown and nothing draws. `count_missing`: every object is counted (else a line is printed for each model of a kind that is New).
    std::vector<Missing> missing() const;
    void missing_near(const gr::Vec3& eye);
    bool count_missing = false;
    // What a film shows, in place of a texture (TextureRef's source and index); without pixels: the texture's own picture again.
    void film(int source, int index, int width, int height, const uint8_t* rgba);
    const LiveStats& live_stats() const { return live_stats_; }

    // Before the pass: what the views see, its instances uploaded.
    void prepare(SDL_GPUCommandBuffer* cmd, const Views& views, const Look& look);
    // Before it, where frames follow each other: the seconds between when the last one was shown and when this one will be. Without: the game's clock as it comes.
    void passed(double seconds) { steady_.frame(seconds), passes_ = true; }
    double smoke_clock() const { return shown_clock(); }
    double game_clock() const { return clock_; }
    // In a pass of `views` with reversed depth cleared to 0.
    DrawStats draw(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& views, const Look& look);
    // What moved by itself since the last frame prepared, and is in view: drawn again with how far it moved (movers.frag), in a
    // pass of `views` over kMoved and a depth of its own cleared to 0. `now`, `last`: the views, without jitter.
    static constexpr SDL_GPUTextureFormat kMoved = gr::Temporal::kMoved, kMovedDepth = gr::Temporal::kMovedDepth;
    size_t movers() const { return moved_.size(); }
    // Balls that hold all of those, where they are now: only there, and where they were, does the smoothing need its dearer shader.
    const std::vector<gr::Ball>& moving_balls() const { return moving_balls_; }
    void draw_movers(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& now, const Views& last);
    // What the smoothing over time would only make a haze of (falling drops), drawn onto what it has made, if draw() was to leave the depth
    // in the frame's alpha. part, size: movers.frag's; history: the format of a second target, which gets nothing.
    struct Over { SDL_GPUTextureFormat format, history; bool srgb; SDL_GPUTexture* frame; SDL_GPUSampler* point; float part[4], size[4]; // (size's last, for draw_small: 1: smoke looks for what is behind it before all else)
                  SDL_GPUTexture* depths = nullptr; float used[2] = {}; bool haze = false, mixed = true, reads = false, first = false; }; // first: smoke and haze that go onto the frame before it is smoothed are kept as light in the second picture. // reads: draw_small's pass reads its own depths (depth_input.h). // depths: for draw_small, the frame's depths alone, as small as its target, of which so much is used. haze: fog and beams go to its second target (but a flare's glow, that goes with a hand); mixed: as light
    void draw_over(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& views, const Over& on);
    // Sparks and drops, small things that only add their light, are left out of the small picture (they were squares, there): these onto what is shown.
    void draw_sparks(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& views, const Over& on);
    bool has_sparks() const; // (or names in the air, which go the same way)
    bool has_real_sparks() const;
    bool sparks_small = false; // they go into the small picture all the same
    void make_ready(int views, SDL_GPUTextureFormat color, SDL_GPUTextureFormat history, bool reads = false, bool first = false); // color, history: Over's format and history; reads: Over's
    // The same into a small picture of its own: `depth` holds the frame's depths already (kSmallDepth, two fresh kSmall: the second is for the haze alone).
    static constexpr SDL_GPUTextureFormat kSmall = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT /* (alpha: how much it hides) */, kSmallDepth = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
    float covered() const { return covered_; }
    bool has_over() const { return (!shown_particles_.empty() || !shown_visors_.empty() || landing.much > 0 || stash.much > 0 || ghosts.any() || has_haze() || has_labels()) && !look_.albedo; }
    // Of that, what goes onto the frame before it is smoothed over time (SmoothingOptions::smoke_first): smoke, fog and beams that no hand has; and what does not: flames, water, visors, marks.
    bool has_first(bool smoke, bool haze) const;
    bool has_after(bool smoke, bool haze) const;
    bool has_haze() const { return !shown_fog_.empty() || !shown_shafts_.empty() || !shown_air_.empty(); }
    void draw_small(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& views, const Over& on);
    // Another number of samples for the passes from here on (none being drawn): the pipelines made again.
    void set_samples(SDL_GPUSampleCount samples);
    std::string summary() const { return summary_; }
    Culling culling;
    Effects effects;
    // What the lenses do not show is hidden first thing in the frame's pass and costs no light then: this outline's outside (in both eyes'
    // clip space; how[0] 0: all is shown).
    Lenses::Numbers hidden;
    float glow_reach = 1; // how far out a flare's glow in a hand is drawn, of its ball's size
    ShadowOptions shadows;
    bool cards = true; // her card is put in by hand: the phones that take it never glow as something to press a button at
    bool try_torch = false; // the player's torch lit, for a look at it (of a running game's level): as it is held, or else at the eye
    struct Held { bool is = false; gr::Vec3 at, axes[3]; } torch_held; // in the game's world; the way it lights is the third
    struct Thin { float most = 0, least = 1; } thin; // smoke that covers the view more than `most` times over (0: any): down to this share of its puffs, each the stronger
    int bounce_parts = 8; // the light that goes round is worked out in so many frames; 0: left as it is
    // The player's hands where the controllers are, in place of the game's own arms; none of them there: not drawn.
    HandPose hands[2];
    const HandRig& hand_rig() const { return rig_; }
    bool own_hands = true; // else the hands the game itself shows of her are drawn with own_body
    float health = 1; // hers, 0..1: on her watch
    float watch_beat = -1, watch_frame = 0; // for a picture of its heart at that moment of a beat, 0..1; and so far on with each frame drawn
    bool scene_body = false;  // the game's own camera looks out of her eyes: what it shows of her there, her arms at work, is drawn though own_body is off
    bool scene_hands = false; // a scene has her: her hands are on her arms, as the game moves them, not the player's
    // A thing of the level's drawn elsewhere than the game has it, and how opaque (0: not at all); by its placement. The game's is not shown.
    struct Elsewhere { int place = -1; float rows[12]; float opacity = 1; bool glows = false, carried = false, worn = false, cued = false, keeps = false, calls = false, tells = false; }; // (cued: blue and from afar, by Look::cue and cue_at; glows: blue, as something to be taken; keeps: in the other colour, what goes into her pockets; calls: in that one, by Look::calls, as it lies there; tells: faintly so, in the hand; carried: by the hand that has the torch; worn: on her head, and no lamp has its shadow)
    std::vector<Elsewhere> elsewhere;
    // The placements that are what she wears on her head, if she does and it is shown; `eye`: the game's.
    std::vector<int> helmets(const gr::Vec3& eye) const;
    // What can be used there glows, though the game has nothing of it do so (null: nothing): the props about that place, a cupboard, a terminal.
    void light_up(const gr::Vec3* at);
    // The slots for the player's card (viewer/card.h): the placements of the card there, and the slot's own space (the middle of its
    // mouth; up, left, into it). phone: an emergency phone's, else a console's, where the game's card is in it.
    struct CardSlot { std::vector<int> cards; gr::Vec3 at, up, left, into; bool phone; };
    const std::vector<CardSlot>& card_slots() const { return card_slots_; }
    // What is loose by its name and small enough for a hand: its placements (one thing may be of several), and its box in the first one's own space
    // (axes of length 1, its middle, halves). lively: the game moves parts of it, which goes on in the hand.
    struct Loose { std::vector<int> places; std::string name; gr::Vec3 middle, half; bool lively; };
    const std::vector<Loose>& loose() const { return loose_; }
    // The small thing the game lets her take along at `at`, its icon's place, as one of loose() (-1: none is seen there). They are not there before they are asked for.
    int pickup_at(const gr::Vec3& at);
    // The flare that the game shows in her hand, as one of loose() (-1: none), and how it lies there: its burning end the way its y goes.
    int held_flare();
    // What the game shows about a flare, its light, its haze and its sparks, goes with it to where the player has it: a move, of all that is so near to a place, by the nearest of them.
    struct Move { gr::Vec3 at; float by[12]; bool held; enum Shows { All, Begins, Goes } shows = All; }; // held: in a hand. Begins: one taken up burning, that the game strikes anew: only its great light, as bright as it was; Goes: the one it was, whose fire is seen for so long, but not its great light
    std::vector<Move> along;
    // Flares of ours that burn: a number for each that stays its own, how it is (its middle; its y the way its burning end points), how long since it was struck, and if in a hand. What it
    // is drawn with is the level's, what it does our own (flare_fire.h). One that is out is still told of for a moment: what it gave off goes on.
    struct Fire { int id; float rows[12], age; bool held; };
    std::vector<Fire> fires;
    bool has_fire() const { return flare_.any(); }
    bool own_flares = false; // the fire and light of the game's flares are not drawn
    const Move* goes_along(float (&rows)[12]) const; // moves them, if so: by which
    // The thrown flares that the game has in the world, or one that lies there: their places. And places as one of loose().
    std::vector<int> flares() const;
    int one_of(const std::vector<int>& places);
    // One more of a thing of loose(), of places the game does not use, lying as that one does; -1: there are none left. And those places given back.
    int copy_of(int loose, bool cap = false); // cap: only that part of a flare
    bool is_cap(int place) const;
    void give_back(int loose);
    // One more of the flares as they are in a hand, its cap on, out of the same spares, though the game has shown none yet; to be put somewhere at once.
    int new_flare();
    // Her watch, while she is undressed, and its soft shadow on her skin: she puts it on with her clothes.
    bool not_yet_on(int renderable) const;
    std::vector<std::array<gr::Vec3, 3>> loose_solid(const Loose& thing) const; // its own triangles, in its box's space from its middle
    const float* place_rows(int place) const { return places_[size_t(place)].rows; } // where the level, or the game, has it
    bool place_shown(int place) const { return places_[size_t(place)].shown; }
    // The triangles near a place that a thing would lie on or bounce off, of the level as it is now (doors, too); not those of `elsewhere`.
    void solid_near(const gr::Vec3& at, float radius, std::vector<std::array<gr::Vec3, 3>>& out) const;
    // The screens of the terminals with text, by the part that has each. film: what plays there (TextureRef's source and index); index below 0: none does.
    struct Screen { int part; std::vector<std::array<float, 3>> points; std::vector<std::array<float, 2>> uvs; std::vector<uint16_t> indices; };
    const std::vector<Screen>& screens() const { return screens_; }
    gr::Vec3 screen_at(const Screen& s) const { return parts_[size_t(s.part)].center; }
    bool screen_shown(const Screen& s) const { return places_[size_t(parts_[size_t(s.part)].place)].shown; }
    std::pair<int, int> screen_film(const Screen& s) const;
    struct ScreenTriangle { std::array<gr::Vec3, 3> at; std::array<std::array<float, 2>, 3> uv; }; // in the world; 0..1 from the picture's left and top
    void screen_triangles(const Screen& s, std::vector<ScreenTriangle>& out) const;
    // The numbers of the doors' keypads (viewer/keypad.h), each a pane of its own; and the one of them that shines green, with how much (0..1).
    const std::vector<Screen>& keypads() const { return keypads_; }
    int keypad_calls = -1;
    float keypad_glow = 0;
    // The buttons that a finger presses (viewer/touch_button.h): their front's middle, the way that faces and its size; how far in each is
    // now, in metres, and how much it shines green.
    struct Button { int place; gr::Vec3 at, out; float radius; float in = 0, glow = 0; };
    std::vector<Button>& buttons() { return buttons_; }
    // The levers that a hand pulls (viewer/lever.h): what moves of each, and the middle of its hinge; side: along the bar; out: towards who pulls it.
    struct Pull { std::vector<int> places; gr::Vec3 hinge, side, up, out; std::vector<int> doors; std::vector<float> middles = {}; }; // doors: which of doors() it lets go; middles: how far along `side` each of places is
    const std::vector<Pull>& levers() const { return levers_; }
    // The generators, and the doors with a lever like theirs, which have no lamps (viewer/pump.h): the bar of its lever, from the hinge along it, down as it goes, out to who pulls it; its three lamps, in turn; the green one, that calls.
    struct Generator { int bar; gr::Vec3 hinge, along, down, out; std::vector<int> lamps; int pilot = -1; gr::Vec3 pilot_at; int button = -1; std::vector<int> behind; std::vector<gr::Vec3> panel_at; bool door() const { return lamps.empty(); } };
    const std::vector<Generator>& generators() const { return generators_; }
    bool covered(const Generator& g) const { // the panel before it, to be cut away, is where it was
        for (size_t i = 0; i < g.behind.size(); i++) if (const float* r = places_[size_t(g.behind[i])].rows; place_shown(g.behind[i]) && gr::length(gr::Vec3{r[3], r[7], r[11]} - g.panel_at[i]) < 0.02f) return true;
        return false;
    }
    bool place_lit(int place) const { const Emits& e = places_[size_t(place)].emits; return e.flags & Emits::Known && !(e.flags & Emits::Off) && e.strength > 0.02f; }
    // Lamps that shine otherwise than the game has them now: how bright, of all they can (0: they are out). And where none does, nor a light or fog of its own.
    std::vector<std::pair<int, float>> lamps;
    std::vector<gr::Vec3> dark;
    // The ladders that can be climbed: a point of the plane of their rungs, the way out of it to who climbs, along the rungs; how high in the world each rung is, upwards, and the floor at the top.
    struct Rungs { gr::Vec3 at, out, side; std::vector<float> up; float top; std::vector<int> places; };
    const std::vector<Rungs>& ladders() const { return ladders_; }
    // The openings of vents in walls (viewer/crawl.h): the middle of the iris that shuts one, and the way out of it into the room.
    struct Vent { gr::Vec3 at, out; };
    const std::vector<Vent>& vents() const { return vents_; }
    // Where a hand is to take hold, shown by its silhouette (viewer/crawl.h): as she would have it there, and how much of it is seen, 0..1. bright: of both, as they pulse.
    struct Ghosts { HandPose hands[2]; float much[2] = {}, bright = 1; bool any() const { return much[0] > 0 || much[1] > 0; } } ghosts;
    // A place on a floor to step to (viewer/ladder.h): a ring there, lines from it up towards `roof` (a height in the world). much: 0..1, 0: none.
    struct Landing { gr::Vec3 at; float roof = 0, much = 0; } landing;
    // Where at her chest a thing is put away, and the sparks on their way there (viewer/stash.h): the spot and how bright it is; of each spark its tip and how bright, and its tail. eye: they face it. much: 0..1, 0: none.
    struct Stash { static constexpr int kSparks = 24; gr::Vec3 eye; std::array<float, 4> spot{}; std::array<std::array<float, 4>, size_t(kSparks)> tip{}, tail{}; float much = 0; } stash;
    // Names in the air (viewer/labels.h): where the middle of its lower edge is, how large (metres), its share of the picture's width, and up to where it is seen; a row of the picture is one's.
    struct Label { gr::Vec3 at; float wide, high, share, far; };
    struct Labels { std::vector<Label> each; std::vector<uint8_t> rgba; int wide = 0, high = 0, rows = 0; }; // (premultiplied)
    static constexpr size_t kMostLabels = 120; // label.vert's
    void set_labels(const Labels& to);
    float labels = 1; // how much of them is seen
    // The suit lockers' doors (viewer/swing.h): what moves of each; from its hinge, at half its height, to its latches; along: from there to its free edge; in: into the locker.
    struct Door { std::vector<int> places; gr::Vec3 hinge, latch, up, along, in; float way = 1; };
    const std::vector<Door>& doors() const { return doors_; }
    bool has_suit(const Door& door) const; // there is one in it now
    float cue_at[4] = {}; // what is cued shines only about there, fading out so far off (metres; 0: all of it)
    double try_stop = 0;      // (and they are stopped so many seconds after it; 0: they are not)
    double try_particles = 0; // (of a level that is not live: its systems of particles, as they are so many seconds after their start; 0: none)
    bool own_body = true; // the running game's player: her own body drawn, too

private:
    enum Kind { Solid, Cutout, Blended, Kinds };
    struct Instance { float rows[12], vertex_scale[4], diffuse_scale[4], atlas[4]; Sint32 room = -1; Uint32 emits = 0; std::array<float, 4> lightmap{0, 0, -1, -1}; }; // emits: packed(); room: whose cube it reflects (-1: its material's own); lightmap: BounceLight::place
    struct Part { Instance instance; gr::Vec3 center, half[3]; float radius, from, to; int group, cell, geometry, place, renderable, other = -1, button = -1; Uint32 under = 0; }; // drawn from .. to metres from its LOD group (-1: always); other: the surface a script gave it
    struct Geometry { Uint32 first_index = 0, index_count = 0; Sint32 vertex = 0; gr::Vec3 center, half; float radius = 0; bool ready = false, skinned = false; };
    struct Surface { float tint[4], shine[4], numbers[4], emission[4], glass[4], dirt[4], shade[4]; Uint32 flags[4]; SDL_GPUTexture* textures[6]; Kind kind; bool two_sided; bool clothes = false, face_shade = false; }; // (the shader's Material first)
    struct Batch { int geometry, surface; size_t first, count; };              // of parts_
    struct Drawn { int geometry, surface; Uint32 first, count; float nearest; bool skinned = false, strips = true, inside = false; }; // of the instances uploaded

    struct Mover { float now[12], was[12], through; };                          // through: 1 if seen through, below 0: a screen; 4 more: it glows more or less than in the last frame; rows (a character's: first bones)
    struct Moved { int geometry; bool skinned; };                               // of movers_, one each
    struct Place { int first, count; float rows[12]; uint64_t owner = 0; bool shown = true; std::vector<int> parts, groups; bool loose = false; uint8_t cull = 0; Emits emits{}; bool taken = false, known = false, lit = false; }; // a placement of the level; known: the game had it shown when it last spoke of it; loose: some of it is in no lightmap
    struct FigurePart { int geometry, renderable; float from, to, reach; }; // reach: how far from the character's own place it may be
    struct Figure { LiveObject object; std::vector<FigurePart> parts; float reach = 0; bool hands = false, own = false; };  // hands: of nothing else; own: hers. One of the running game's characters' parts
    static void as_housing(Part& light);
    void find_housings(const Level& level, const std::vector<Mesh>& meshes);
    void put(Part& part) const; // its bounds, from where its instance is
    void make_mover_pipelines(int views);
    void make_pipelines(SDL_GPUTextureFormat color, SDL_GPUTextureFormat depth, SDL_GPUSampleCount samples, int views, bool foveated);
    struct LightRecord { float place[4], color[4], direction[4], shape[4], more[4], across[4], up[4]; };
    struct Grid { std::vector<LightRecord> records; std::vector<std::array<float, 4>> balls; std::vector<Uint32> table; std::vector<std::array<Uint32, 4>> lists; std::vector<std::array<Uint32, 3>> entries; size_t fullest = 0, cut = 0; }; // entries: cell, weight, light
    void make_grid(gr::Vec3 low, gr::Vec3 high); // of lit_
    void shape_beam(LightRecord& to, const Light& light) const;
    void find_strips(const Grid& grid);
    void fill_grid(Grid& grid) const; // over grid_ and grid_size_
    struct Lit { uint64_t id; Light light; bool torch = false, flare = false; }; // a light there is; the torch: the player's
    Beam beam_of(const Light& light) const;
    void plan_shadows(gr::Vec3 eye, const float (&planes)[2][4][4], int views); // which lamps have maps, and which are drawn now
    void gather_casters();                 // what is in those' beams
    void draw_shadows(SDL_GPUCommandBuffer* cmd);
    void make_shadow_pipelines();
    static void set_part(Instance& instance, const uint8_t* constants); // its tints, from a placement's constants
    // A decal (family 17, feature 43) that covers no color (44) and gives no light (35): it changes the normals under it alone, which are drawn by then.
    static bool only_dents(uint64_t features) { return features >> 43 & 1 && !(features >> 44 & 1) && !(features >> 35 & 1); }
    static constexpr Uint32 kVertexBytes = 36, kAlphaMap = 16, kAlphaRed = 32; // (level_renderer.cpp's)
    void light_around(SDL_GPUCommandBuffer* cmd, gr::Vec3 eye); // the running game's lights, about the eye
    SDL_GPUTexture* texture(gr::Uploader& up, const TexturePack& pack, const Texture& t);
    void load_gobos(gr::Uploader& up);
    void load_cubes(gr::Uploader& up, const Rooms& rooms);
    int surface(gr::Uploader& up, int material); // made the first time it is asked for
    void swap_parts(const LivePart* parts, uint32_t count);

    // A system of particles (particles.cpp): what its shaders are told (particles.glsl), and one of them in the level.
    struct ParticleSystem { float rows[12], time[4], life[4], size[4], shape[4], area[4], launch[4], fall[4], turn[4], near[4], frames[4], wind[4], middle[4], across[4], upward[4], grid[4]; Sint32 cells[4]; float look[4], tint[4], more[4], around[4], flow[4], tint_mid[4], tint_end[4], speeds[4], sway[4], swing[4], bounds[4], ramp[4], far[4], kind[4], stay[4], stood[8][4]; };
    struct Particles { ParticleSystem is; SDL_GPUTexture *picture, *flow, *ramp; Uint32 count; bool laid, upright, round; }; // laid: moved by the processor; upright: faces the eyes, but only about the vertical
    struct Born { float number, age; gr::Vec3 at, x, y, z; }; // a puff, and how what it comes from stood then
    struct Emitter { int renderable; float rows[12], numbers[24]; Uint32 first = 0, count = 0; std::vector<LivePuff> puffs; mutable gr::Vec3 faces{}; // (which of puffs_; those last drawn)
                     bool placed = false, were_placed = false, stays = false; float stood[12]; std::vector<Born> born; }; // of a flare (set_free): these, and those before, are where they are in the world; it stays where it began, `stood`
    struct Ending { Emitter of; double at; }; // a system the game has stopped, and when: what of it is in the air goes on until it has ended
    void stop(uint64_t id);
    void end(const Emitter& e);
    void go_on(double now);
    void set_free();
    void let_out(Emitter& e, const Particles& p, const float (&r)[12]);
    struct Burning { FlareFire fire; Fire is; double began; std::array<Emitter, size_t(FlareFire::kJets) + 1> of; }; // began: as shown_clock() has it; the last of them: the sparks that the GPU moves
    std::map<int, Burning> burning_;
    FlareSurfaces flare_;
    bool left_out(int renderable) const { return own_flares && flare_.game.contains(renderable); }
    void burn(); // each frame, before all else: how `fires` go on
    void light_fires(); // into lit_
    void puff_fires();  // into puffs_, and burning_'s own
    float covered_ = 0; // how many times over the view is covered by smoke (about)
    gr::Vec3 burns_{2.8f, 0.075f, 0.01f}; // the great light of a flare in a hand, once it burns
    std::vector<Ending> endings_;
    gr::Vec3 faced_{1e9f, 0, 0}; // what the cards of particles and of beams face (gather_particles);
    double turned_at_ = 0;        // as of when: the time of the last frame drawn
    SteadyClock steady_;          // the game's clock for what is drawn
    bool passes_ = false;         // `passed` tells it how time goes
    double shown_clock() const { return passes_ && effects.steady_smoke ? steady_.now() : clock_; }
    std::deque<std::pair<double, gr::Vec3>> stood_; // where the eyes were, by the game's clock: a card of smoke faces where they were as it began (Effects::smoke_stays)
    void find_particles(gr::Uploader& up, const Level& level);
    bool follow_particles(const LiveObject& object);
    void make_particle_pipeline(int over, SDL_GPUTextureFormat color, SDL_GPUTextureFormat depth, SDL_GPUSampleCount samples, int views, bool foveated);
    void make_haze_pipelines(int views, bool reads);
    void make_visor_pipeline(int over, SDL_GPUTextureFormat color, SDL_GPUTextureFormat second, int views);
    void gather_particles(SDL_GPUCommandBuffer* cmd, const Views& views);
    void draw_particles(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& views, int over, DrawStats* stats, bool sparks = false);
    struct ShownParticles { const Particles* of; ParticleSystem is; Uint32 first, count; float away; enum As { Cards, Round, Sparks } as = Cards; bool early = false; /* smoke, and in no hand */ };
    std::vector<ShownParticles> shown_particles_; // this frame's, the farthest first
    std::vector<LivePuff> told_;                  // those the processor moves, as the game's last frame has them;
    std::vector<LivePuff> puffs_;                 // and as they are drawn: at shown_clock()
    SDL_GPUBuffer* puff_buffer_ = nullptr;
    SDL_GPUTransferBuffer* puff_staging_ = nullptr;
    Look look_;                             // the last drawn with
    std::vector<Button> buttons_;
    std::map<int, Particles> particles_;    // by renderable: those that can be drawn
    std::map<uint64_t, Emitter> emitters_;  // those that are on, by the game's object
    SDL_GPUBuffer* seeds_ = nullptr;        // each particle's own number, the same for all systems
    struct Visor { int place; SDL_GPUBuffer *corners, *indices; Uint32 count; SDL_GPUTexture* pictures[5]; float often, drops; bool black = false; }; // visor.cpp; black: no glass, but what closes the helmet below; pictures: by visor.frag's bindings, the third the frame's
    struct VisorNumbers { float rows[12], grid[4]; int32_t cells[4]; float around[4], look[4]; }; // visor.glsl's
    void round_of(float (&to)[4], uint64_t name, const gr::Vec3& at, bool wants);
    std::vector<int> helmets_; // of places_
    std::set<int> suit_helmets_; // of those: a spacesuit's, of five pieces each
    std::vector<Visor> visors_;
    std::vector<std::pair<const Visor*, VisorNumbers>> shown_visors_;
    SDL_GPUGraphicsPipeline* visor_pipelines_[5] = {}; // by make_particle_pipeline's `over`
    // Fog and beams of light (haze.cpp).
    struct Haze { int renderable; float rows[12], numbers[13]; };
    std::array<Haze, 4> glow_of(const Burning& b, size_t& count) const;
    struct Sheet { SDL_GPUBuffer *corners, *indices; Uint32 count; float reach; };
    struct Shaft { int sheet; SDL_GPUTexture *dust, *beam; float distance, angle, start, softness, thickness, speed, scale; bool turns; }; // turns: about its length, to the eye
    struct FogNumbers { float place[4], light[4], thick[4], fades[4]; };   // fog.vert's Ball
    struct ShaftNumbers { float rows[12], light[4], fades[4], dust[4]; };  // shaft.vert's Beam
    // render/planet.cpp
    struct PlanetKind { uint64_t features; SDL_GPUTexture* pictures[3]; float clear, bright, detail, cycle, speed, scale, push, narrow, boost, falls, slides[2], wraps, rim[3], dark_rim[3], tint[3]; SDL_GPUBuffer *corners, *indices; Uint32 count; };
    struct Planet { int kind; float rows[12], numbers[20]; };
    std::map<int, PlanetKind> planet_kinds_; // by their parts
    std::map<uint64_t, Planet> planets_;     // that the game shows
    SDL_GPUGraphicsPipeline* planet_pipeline_[2] = {};
    void find_planets(gr::Uploader& up, const Level& level);
    bool follow_planet(const LiveObject& object);
    void make_planet_pipelines(SDL_GPUSampleCount samples);
    void release_planets(bool all);
    bool draw_planets(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Look& look, DrawStats& stats);
    void find_haze(gr::Uploader& up, const Level& level);
    bool follow_haze(const LiveObject& object);
    void gather_haze(const Views& views, const std::function<bool(const gr::Vec3&, const gr::Vec3 (&)[3], float)>& in_view);
    void draw_haze(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& views, const Over& on);
    void release_haze();
    std::map<int, uint64_t> fogs_;     // by renderable: the features of those that can be drawn
    std::map<int, Shaft> shafts_;      // as well
    std::vector<Sheet> sheets_;
    struct Glow { Haze of; gr::Vec3 off; };
    std::vector<Glow> glows_; // of a flare that burns in a hand, from its great light,
    gr::Vec3 great_at_{};     // which is here now,
    int great_ = -1;          // and burns (Move::All), or is only struck yet (Begins); -1: there is none
    std::map<uint64_t, Haze> hazes_;   // those that are on, by the game's object
    struct ShownFog { float away; FogNumbers is; };
    struct ShownShaft { const Shaft* of; ShaftNumbers is; };
    struct AirNumbers { float place[4], way[4], across[4], up[4], light[4], shape[4], map[4]; }; // beam.glsl's Beam
    struct Air { Light lamp; float color[3], thick; };
    std::set<int> air_kinds_;          // the parts that are a lamp's light in the air
    std::map<uint64_t, Air> airs_;     // those that are on, by the game's object
    std::vector<AirNumbers> shown_air_;
    float air_turn_ = 0;
    SDL_GPUGraphicsPipeline* air_pipeline_[2] = {};
    void follow_air(uint64_t id, const Light& lamp, uint32_t first, uint32_t count, const uint8_t* constants);
    std::vector<ShownFog> shown_fog_;      // this frame's, the farthest first
    std::vector<ShownShaft> shown_shafts_; // by what they are drawn with
    SDL_GPUGraphicsPipeline *fog_pipeline_[2] = {}, *shaft_pipeline_[2] = {}; // the second: in a pass that reads its own depths
    SDL_GPUBuffer *ball_ = nullptr, *ball_indices_ = nullptr;
    Uint32 ball_count_ = 0;
    static bool is_worn(const std::string& model);
    void find_helmets(gr::Uploader& up, const Level& level);
    void gather_visors();
    void draw_visors(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& views, int over, SDL_GPUTextureFormat color, SDL_GPUTextureFormat second, const SDL_GPUTextureSamplerBinding& frame);
    SDL_GPUGraphicsPipeline* particle_pipelines_[6][4] = {}; // by make_particle_pipeline's `over`; those the GPU moves, those that are laid out, and both as soft balls
    SDL_GPUTexture* wisps_ = nullptr; // noise for those, the same at each end as at the other
    void make_wisps();
    double clock_was_ = 0;                 // and in the frame before
    double clock_ = 0;                      // the game's

    gr::GpuContext& gpu_;
    struct { SDL_GPUTextureFormat color, depth; int views; bool foveated; } made_{}; // what the pipelines are for
    SDL_GPUGraphicsPipeline* hide_pipeline_ = nullptr; // `hidden`
    // Leaner forms of the everyday surfaces' shader for solid ones that stand (level.frag's MAY and STRIPS): most of what is seen has few features, and no strip light by it.
    struct Form { Uint32 may; bool strips; };
    static constexpr int kForms = 3;
    static const Form kLean[kForms]; // each fits less than the one before
    SDL_GPUGraphicsPipeline* inside_[2] = {}; // a helmet's that is worn; both faces, the front alone
    SDL_GPUGraphicsPipeline* lean_[kForms][2] = {}; // both faces, the front alone
    int form_of(const Surface& s, bool strips) const; // the leanest that has all it needs; -1: none
    std::vector<std::array<float, 4>> strips_;        // the balls that hold all that the strips here light, this frame's
    SDL_GPUGraphicsPipeline* pipelines_[2][2][Kinds][2] = {}; // everyday surfaces, panes and eyes (WHOLE); placed, skinned; both faces, the front alone
    SDL_GPUBuffer *vertices_ = nullptr, *indices_ = nullptr, *instances_ = nullptr;
    SDL_GPUBuffer *skin_ = nullptr, *bones_ = nullptr; // the first vertices' bones and weights; the frame's bones
    SDL_GPUTransferBuffer* bone_staging_ = nullptr;
    SDL_GPUBuffer *lights_ = nullptr, *cells_ = nullptr, *lists_ = nullptr;
    SDL_GPUTransferBuffer* staging_ = nullptr;
    SDL_GPUTexture* flat_ = nullptr;
    SDL_GPUTexture* grades_[2] = {}; // the plain curve; the game's (render/grade.h)
    void load_grades();
    SDL_GPUTextureSamplerBinding grade() const { return {grades_[look_.graded], gpu_.sampler(true, true, true)}; }
    SDL_GPUTexture* cubes_ = nullptr;   // the rooms' cubes and the materials' own, one after another
    SDL_GPUBuffer* rooms_ = nullptr;    // a record each, in that order
    std::map<std::pair<int, int>, int> cube_at_; // a material's own: where from and which -> its place there
    SDL_GPUTexture* gobos_ = nullptr;   // the pictures in the spotlights' beams, 8 x 8 of them
    std::map<std::pair<int, int>, float> gobo_at_; // where from and which -> its place there and 1; what is behind the point: how much of the light it lets through
    std::unique_ptr<BounceLight> bounce_; // none: the level has no table for it
    std::vector<SDL_GPUTexture*> textures_;
    std::vector<Geometry> geometry_;
    struct BoneBall { int bone; gr::Vec3 middle; float radius; }; // at rest: all that this bone moves some of is in it
    std::map<int, std::vector<BoneBall>> bone_balls_;              // by geometry, of the skinned ones
    static std::vector<BoneBall> bone_balls(const Mesh& mesh);
    std::vector<Surface> surfaces_;
    Materials materials_;
    TexturePack own_, shared_;          // the level's textures, and those all levels share
    std::map<int, int> surface_of_;     // by material
    std::map<std::pair<int, int>, SDL_GPUTexture*> held_; // by where from and which
    struct Film { SDL_GPUTexture *own, *shown; int width, height; std::vector<uint32_t> some; Uint64 changed = 0; }; // (some of its texels, to know when it changes)
    std::vector<Screen> screens_, keypads_;
    std::map<std::pair<int, int>, Film> films_; // likewise: those of held_ that are a film now
    std::map<std::array<uint32_t, 4>, int> material_at_;  // by shader and constants: as the running game's are known
    std::unordered_multimap<int, int> parts_of_; // renderable -> of parts_ (live)
    std::vector<int> others_;           // of parts_: those with another surface
    std::vector<Part> parts_;
    std::vector<int> batch_surface_;    // by part: its own surface
    std::vector<Batch> batches_;
    std::vector<Drawn> drawn_;
    std::vector<gr::Vec3> groups_, group_middles_; // in the world; in the model
    std::vector<Place> places_;
    std::unordered_multimap<int, int> places_by_first_;
    std::unordered_map<uint64_t, int> owned_; // the game's object -> its place, or below 0: none, -1 - its type
    std::unordered_map<uint64_t, Lit> live_lights_; // those that are lit
    Level level_;                       // (live alone, without the meshes' own bytes)
    HandRig rig_;
    std::map<int, std::array<int, 2>> cut_of_; // her arms' geometry -> the same cut behind the wrist, and what closes that
    int black_ = -1;                    // a surface with no light on it
    std::vector<char> of_hands_;        // by submesh: a character's hands, or what is on them
    std::vector<CardSlot> card_slots_;
    std::vector<bool> of_phone_; // by placement: a part of an emergency phone, or of a lever: what a hand is for
    std::vector<Loose> loose_;
    std::vector<Pull> levers_;
    std::vector<Door> doors_;
    std::vector<int> suits_; // of places_: those that hang in lockers
    struct Shape { Uint32 point = 0, index = 0, count = 0; };
    std::vector<Shape> solids_;         // by submesh: what of the two below is its
    std::vector<std::array<int16_t, 3>> solid_points_; // 32767: half the submesh's box from its middle
    std::vector<uint16_t> solid_indices_;
    void find_loose(const Level& level);
    int as_loose(const std::vector<int>& places, const std::string& name);
    void find_levers(const Level& level);
    void find_generators(const Level& level);
    std::vector<Generator> generators_;
    bool darkened(const gr::Vec3& at) const { return std::any_of(dark.begin(), dark.end(), [&](const gr::Vec3& d) { return gr::length(at - d) < 0.04f; }); }
    void find_ladders(const Level& level);
    void find_vents(const Level& level);
    std::vector<Vent> vents_;
    std::vector<int> ghost_shapes_; // the hands' meshes, as they are drawn for a silhouette;
    Uint32 ghost_bones_ = 0;        // its bones' first; 0: there is none this frame
    static constexpr Uint32 kVertex = 36, kSkin = 8; // bytes of a mesh's vertex, and of its bones
    enum class Mark { Landing, Stash, Ghosts, Labels };
    void make_mark_pipeline(Mark mark, int over, SDL_GPUTextureFormat color, SDL_GPUTextureFormat second, int views); // landing.cpp
    void draw_marks(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& views, int over, SDL_GPUTextureFormat color, SDL_GPUTextureFormat second, const SDL_GPUTextureSamplerBinding& frame);
    SDL_GPUGraphicsPipeline* mark_pipelines_[4][5] = {};
    bool has_labels() const { return !labels_.empty() && effects.labels && labels > 0; }
    void draw_labels(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& views, int over, SDL_GPUTextureFormat color, SDL_GPUTextureFormat second, const SDL_GPUTextureSamplerBinding& frame); // labels.cpp
    std::vector<Label> labels_;
    int label_rows_ = 0;
    SDL_GPUTexture* label_names_ = nullptr;
    SDL_GPUSampler* label_sampler_ = nullptr;
    std::vector<Rungs> ladders_;
    void add_spares(Level& level);
    void note(const LiveObject& o); // into missing_, if there is something of it that is not drawn
    std::map<std::pair<int, int>, Missing> missing_;
    std::set<std::tuple<uint32_t, uint32_t, bool>> judged_;
    size_t spares_from_ = 0; // the placements from here on are for what the game makes as it goes
    static constexpr uint64_t kOurs = ~uint64_t(0); // the owner of one of those that is not the game's: what the player has let go of (copy_of)
    bool box_of(const std::vector<int>& places, gr::Vec3& low, gr::Vec3& high) const; // in the first one's own space, metres
    void keep_solid(const std::vector<Mesh>& meshes);
    bool is_solid(const Part& part, size_t i) const; // of parts_
    std::map<int, int> clear_of_;       // a surface -> the same, seen through
    std::map<int, std::array<float, 12>> elsewhere_before_; // where those were drawn last
    std::map<int, float> shone_;        // and how brightly they glowed
    float glow_before_ = 0;             // Look::glow in the last frame
    size_t game_bones_ = 0;             // the numbers of posed_ that are the game's
    void find_card_slots(const Level& level);
    std::vector<uint64_t> hand_parts_;  // of figures_: the hands that are drawn
    std::vector<int> lit_up_;           // of places_: light_up()'s
    gr::Vec3 lit_at_{1e9f, 0, 0};
    std::vector<int> taken_;            // of places_: elsewhere's
    // Her watch's dials: the mesh of both, whose picture is ours.
    void find_watch(const Level& level, std::vector<Mesh>& meshes);
    void beat_watch();
    void draw_watch(SDL_GPUCommandBuffer* cmd);
    std::unique_ptr<WatchFace> watch_;
    SDL_GPUTexture* watch_pictures_[2] = {}; // with the heart faint, and all there: it blinks by the one or the other being drawn
    double watch_at_ = 0; // beats
    Uint64 watch_last_ = 0;
    bool watch_heart_ = true;
    std::map<int, float> glowed_; // places that our glow was on in the last frame, and how much
    float watch_new_ = 0; // as a mover's `through`: how much of the new frame the smoothing over time wants there, as the picture is another than in the last
    SDL_GPUTransferBuffer* watch_staging_ = nullptr;
    int watch_shows_ = -2; // steps of the bar, as WatchFace::picture has it; -2: nothing yet
    std::set<int> watch_materials_, watch_surfaces_;
    std::map<int, int> watch_hearts_; // a mesh of the dials -> one of only what the heart covers, a hair before it
    bool watch_whole_ = false;        // more than the heart is another than in the last frame
    std::vector<int> figure_surfaces_;  // by renderable: a character's surface, or -1
    std::unordered_map<uint64_t, Figure> figures_;
    std::vector<float> posed_, posed_before_; // the frame's bones, 12 numbers each; the last one's drawn
    std::unordered_map<uint64_t, Uint32> pose_before_; // a character's part -> its first bone in those
    std::unordered_map<int, std::array<float, 12>> rows_before_; // the parts moved since the last frame drawn: where they were in it
    std::vector<Moved> moved_;
    std::vector<gr::Ball> moving_balls_;
    SDL_GPUBuffer* movers_ = nullptr;
    SDL_GPUTransferBuffer* mover_staging_ = nullptr;
    SDL_GPUGraphicsPipeline* mover_pipelines_[2] = {}; // placed, skinned
    std::vector<Lit> lit_;
    std::unordered_map<uint64_t, int> map_of_; // a light's map, as in level.frag
    std::unique_ptr<ShadowMaps> maps_;
    std::vector<ShadowMaps::Lamp> lamps_;
    std::vector<ShadowMaps::Map> to_draw_;
    std::vector<std::array<float, 4>> stirred_; // balls in which something has moved since the last frame
    struct Cast { size_t map; int geometry, surface; Uint32 first, count; bool skinned; };
    std::vector<Cast> casts_;
    std::vector<Instance> casters_;
    Uint32 casters_room_ = 0;                  // for so many
    SDL_GPUBuffer* caster_buffer_ = nullptr;
    SDL_GPUTransferBuffer* caster_staging_ = nullptr;
    SDL_GPUGraphicsPipeline* shadow_pipelines_[2][2][3] = {}; // placed, skinned; solid, cut out; both faces, the front, the front of what a beam turns over
    Light torch_light_{};
    int torch_first_ = -1;                     // the part the torch's light is, of the level's
    Grid now_;
    SDL_GPUTransferBuffer* light_staging_ = nullptr;
    LiveStats live_stats_;
    bool live_ = false;
    std::vector<float> away_; // the groups' distance this frame
    Occluders occluders_;
    struct Cell { gr::Vec3 low{1e9f, 1e9f, 1e9f}, high{-1e9f, -1e9f, -1e9f}; };
    std::vector<Cell> part_cells_; // boxes around the parts near one another (Part::cell; -1: a large one, alone)
    std::vector<char> cell_seen_;
    std::array<OcclusionView, 2> occlusion_;
    double cull_ms_ = 0;
    size_t blocks_ = 0; // textures the GPU reads in the game's own blocks
    float grid_[4] = {};
    Sint32 grid_size_[4] = {};
    std::string summary_;
};

} // namespace iso
