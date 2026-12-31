// The Model editor's meshes: objects made of polygons that can be edited like
// in Blender (extrude, inset, bevel, loop cut, knife, subdivide, mirror...),
// saved as a .glb the game (and Blender) can read.
//
// Space: metres, Y up, the front is +Z (glTF's), a body's left side is +X.
// Each object is a named piece: "head", "arm_l"... move with that part of the
// body, "mag" is a gun's magazine (body.hpp, boneForName).
#pragma once
#include <string>
#include <vector>
#include "raylib.h"

enum EditKind { EDIT_BODY, EDIT_GUN };

struct EditObject {
    std::string name = "body";
    unsigned char col[3] = {220, 220, 225};
    bool smooth = false;  // smooth shading
    bool mirror = false;  // a mirror modifier: the other half (x -> -x) is made for you
    std::vector<Vector3> v;              // vertices
    std::vector<std::vector<int>> f;     // faces: vertex indices, anticlockwise seen from outside
    std::vector<char> sel;               // selected vertices (edit mode)

    void fixSel() { sel.resize(v.size(), 0); }
    bool faceSelected(size_t i) const;
    int selectedCount() const;
    Vector3 center() const;          // of its bounding box
    Vector3 selCenter() const;       // of the selected vertices (or the whole object)
    Vector3 faceNormal(size_t i) const;
    Vector3 faceCenter(size_t i) const;
};

struct EditModel {
    int kind = EDIT_BODY;
    std::vector<EditObject> objs;
    size_t triangles() const;  // with mirrors
};

// Shapes to add (at `at`, sized `s`).
enum Primitive { PRIM_CUBE, PRIM_SPHERE, PRIM_CYLINDER, PRIM_CONE, PRIM_TORUS, PRIM_PLANE, PRIM_CAPSULE, PRIM_WEDGE, PRIM_COUNT };
extern const char* const kPrimitiveNames[PRIM_COUNT];
EditObject makePrimitive(int prim, Vector3 at, float s);
// Something to start from: a blocky astronaut with its pieces named, or a gun.
EditModel templateModel(int kind);

// Kitbashing: ready-made pieces to drop into a model.
struct KitPart {
    std::string label;
    std::vector<EditObject> objs;
};
std::vector<KitPart> kitParts(int kind);  // the gun parts kit, or body extras

// Edits, on the selected vertices of one object. Each returns false (and
// changes nothing) when there's nothing to do it to.
bool extrudeFaces(EditObject& o);      // the selected faces, as one region; the new faces are selected
bool extrudeEdges(EditObject& o);      // selected boundary edges grow a row of faces
bool insetFaces(EditObject& o, float amount, bool individual);
bool bevelVertices(EditObject& o, float amount);  // cut off each selected corner
bool bevelEdges(EditObject& o, float amount);     // round off each selected edge (two cuts and a face)
bool subdivideFaces(EditObject& o);    // the selected faces (all if none) into quads
void smoothSubdivide(EditObject& o);   // Catmull-Clark, the whole object
bool loopCut(EditObject& o, int a, int b, float at);  // through the ring of quads across edge a-b
bool knifeCut(EditObject& o, const std::vector<std::pair<std::pair<int, int>, float>>& cuts);  // points on edges, in order
bool mergeSelected(EditObject& o);     // into one vertex at their middle
bool fillSelected(EditObject& o);      // a face through the selected vertices
bool deleteSelected(EditObject& o, bool facesOnly);
bool duplicateSelected(EditObject& o); // the selected faces, as new selected ones
bool flipSelected(EditObject& o);      // turn the selected faces (all if none) inside out
void recalcNormals(EditObject& o);     // make the faces point outward
void mirrorSelected(EditObject& o, int axis);  // flip the selected vertices across the axis's 0
void applyMirror(EditObject& o);       // make the mirror modifier real
bool separateSelected(EditObject& o, EditObject& out);  // selected faces into a new object
void joinObjects(EditObject& into, const EditObject& from);
void removeUnused(EditObject& o);      // vertices no face uses, and broken faces
std::vector<std::pair<int, int>> edgesOf(const EditObject& o);
void selectLinked(EditObject& o);      // grow the selection to everything connected

// The faces as triangles, mirror included: positions, normals and colours,
// ready for the GPU. `tint` (may be null): per face, a colour to use instead.
struct TriSoup {
    std::vector<float> pos, nrm;
    std::vector<unsigned char> col;
};
void triangulate(const EditObject& o, TriSoup& out, const std::vector<char>* faceTint = nullptr, Color tint = {});

// Files. The .glb has one node and mesh per object, coloured by material,
// and carries the editable model (so it opens here again just as it was).
std::string modelText(const EditModel& m);
bool parseModelText(const std::string& s, EditModel& m);
std::string writeGlb(const EditModel& m);
// Opens a model to edit: our own .glb as it was saved, or any .glb or .obj
// the game can read, as triangles welded together.
bool loadEditModel(const std::string& hash, int kind, EditModel& out, std::string& err);

// Models made in the editor (kept in the models folder, on this computer).
struct MadeModel {
    std::string hash, name;
    int kind = EDIT_BODY;
};
std::vector<MadeModel> madeModels();
void rememberMadeModel(const MadeModel& m, const std::string& replaces = "");
void forgetMadeModel(const std::string& hash);
// Saves it in the models folder and gives its hash ("" and err on failure).
std::string saveEditModel(const EditModel& m, std::string& err);
