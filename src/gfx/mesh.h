#pragma once
// Reusable GPU meshes. Sphere meshes provide UNIT positions at attribute
// location 0 (which double as normals); shaders scale by radius and may
// displace along the normal. Lines are used for orbits and the reticle.
#include "platform/gl_loader.h"

namespace se {

struct Mesh {
    GLuint  vao = 0, vbo = 0, ibo = 0;
    GLsizei indexCount  = 0;   // for glDrawElements (0 if non-indexed)
    GLsizei vertexCount = 0;   // for glDrawArrays
    GLenum  primitive   = GL_TRIANGLES;

    void bind() const   { glBindVertexArray(vao); }
    void draw() const;
    void destroy();
};

// Cube-sphere: 6 faces, `resolution` vertices per edge. Attribute 0 = unit pos.
// Good for planets (more uniform than a UV sphere, ready for cube-quadtree LOD).
Mesh makeCubeSphere(int resolution);

// UV sphere, attribute 0 = unit position. Handy for stars.
Mesh makeUVSphere(int rings, int sectors);

// Unit circle in the XZ plane as a GL_LINE_LOOP (attribute 0 = position).
Mesh makeCircleLine(int segments);

} // namespace se
