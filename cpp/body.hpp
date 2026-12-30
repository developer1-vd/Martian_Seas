#pragma once
// Custom player models, made in the Body maker (Shop > Body): the astronaut's
// shape (height, build, head, arm and leg length, helmet), parts to add (horns,
// antennae, ears, wings, tail, backpack, halo), and a model of your own made in
// Blender or 3ds Max (.glb or .obj) that takes the astronaut's place.
//
// A body is a short recipe on one line, like an emote. An imported model is a
// file in the models folder named after its hash; the recipe names the hash,
// and a game passes the file to anyone who doesn't have it yet. Bodies only
// change how you look: everyone keeps the same hitbox.
//
// An imported model moves with the walk and emote animations when its pieces
// are named for the body part they are (in Blender's outliner): head, body,
// arm_l, arm_r, forearm_l, forearm_r, leg_l, leg_r, shin_l, shin_r, foot_l,
// foot_r ("left"/"right", ".L"/".R" work too). A model with no such names is cut
// up by height and side on its own.
#include <cstdint>
#include <string>
#include <vector>

enum BodyPartKind { PART_HORNS, PART_ANTENNAE, PART_EARS, PART_WINGS, PART_TAIL, PART_BACKPACK, PART_HALO, PART_COUNT };
inline const char* const kBodyPartNames[PART_COUNT] = {"Horns", "Antennae", "Ears", "Wings", "Tail", "Backpack", "Halo"};

enum HelmetShape { HELMET_ROUND, HELMET_TALL, HELMET_WIDE, HELMET_ROBOT, HELMET_COUNT };
inline const char* const kHelmetNames[HELMET_COUNT] = {"Round", "Tall", "Wide", "Robot"};

struct BodyPart {
    bool on = false;
    float size = 1;  // 0.5 .. 1.6
    unsigned char color[3] = {230, 80, 60};
};

// How you walk: the default is the astronaut's own walk.
enum WalkArms { ARMS_SWING, ARMS_FORWARD, ARMS_BEHIND, ARMS_COUNT };
inline const char* kWalkArmNames[ARMS_COUNT] = {"Swing", "Out in front", "Behind the back"};
struct WalkStyle {
    float stride = 1;   // 0.4 .. 1.6: how far the legs swing
    float tempo = 1;    // 0.6 .. 1.6: how quickly the steps come
    float bounce = 1;   // 0 .. 3: up and down
    float swing = 1;    // 0 .. 2.5: arm swing
    float sway = 1;     // 0 .. 3: hips rolling side to side
    float lean = 0;     // -0.3 .. 0.5 radians, + forward
    float knees = 1;    // 0 .. 2.5: knee lift
    float crouch = 0;   // 0 .. 0.5: knees bent all the way
    float wide = 0;     // 0 .. 2: feet apart
    int arms = ARMS_SWING;
    bool robot = false;  // jerky steps, stiff knees
    bool operator==(const WalkStyle& o) const;
};
struct WalkPreset { const char* name; WalkStyle w; };
const std::vector<WalkPreset>& walkPresets();  // the first is the normal walk
int walkPresetOf(const WalkStyle& w);          // -1: a walk of your own

struct CustomBody {
    float height = 1;  // 0.8 .. 1.2 (the whole body)
    float build = 1;   // 0.8 .. 1.35 (shoulders and chest)
    float head = 1;    // 0.8 .. 1.5
    float arms = 1;    // 0.85 .. 1.2
    float legs = 1;    // 0.85 .. 1.2
    int helmet = HELMET_ROUND;
    BodyPart parts[PART_COUNT];
    std::string model;  // an imported model's hash (32 hex), "" none
    int modelTurn = 0;  // quarter turns, if the model faces the wrong way
    WalkStyle walk;
    std::string walkClip;  // a walk cycle made in the Animator (clip.hpp hash), "" none
};

std::string encodeBody(const CustomBody& b);
bool decodeBody(const std::string& recipe, CustomBody& b);  // false: not a body, or broken
const CustomBody* bodyFor(const std::string& recipe);      // decoded and kept (nullptr: none)
bool isModelHash(const std::string& h);

// ---- imported models ----
constexpr size_t kMaxModelBytes = 512 * 1024;
// Which bone a piece hangs on.
enum ModelBone { BONE_BODY, BONE_HEAD, BONE_ARM_L, BONE_ARM_R, BONE_FORE_L, BONE_FORE_R, BONE_LEG_L, BONE_LEG_R,
                 BONE_SHIN_L, BONE_SHIN_R, BONE_FOOT_L, BONE_FOOT_R,
                 BONE_MAG,  // a gun's magazine ("mag", "magazine"); on a body it goes with the body
                 BONE_COUNT };
int boneForName(const std::string& name);  // -1: no part of the body in the name

struct ModelGeo {
    // One list of triangles per bone, in the astronaut's space at rest: metres,
    // feet at y 0, facing +X, its right side +Z.
    std::vector<float> pos[BONE_COUNT], nrm[BONE_COUNT];
    std::vector<unsigned char> col[BONE_COUNT];  // RGBA per vertex
    bool named = false;  // pieces were named (else cut up by position)
    size_t triangles = 0;
};
// Reads a .glb (binary glTF) or .obj file. ext: "glb" or "obj".
bool parseModel(const std::string& bytes, const std::string& ext, int turn, float height, ModelGeo& out, std::string& err);

// The models folder (in the data folder) and files in it.
std::string modelsDir();
std::string modelPath(const std::string& hash);  // "" if not here
// Checks a file and copies it into the models folder; gives its hash.
bool importModel(const std::string& path, std::string& hash, std::string& err);
// Saves a model that came over the network (checked against its hash).
bool storeModel(const std::string& hash, const std::string& ext, const std::string& bytes);
bool readModel(const std::string& hash, std::string& ext, std::string& bytes);

// Sending a model in a game: "MFILE hash ext part parts base64" lines.
std::vector<std::string> modelChunks(const std::string& hash);
// Collects MFILE lines; true when a whole model has arrived and was stored.
struct ModelInbox {
    struct Part { std::string ext; std::vector<std::string> parts; size_t got = 0; };
    std::vector<std::pair<std::string, Part>> busy;
    bool add(const std::string& line, std::string& doneHash);
};
std::string base64Encode(const std::string& s);
std::string base64Decode(const std::string& s);
