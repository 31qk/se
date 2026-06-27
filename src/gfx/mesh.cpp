#include "gfx/mesh.h"
#include "core/math.h"
#include <vector>
#include <cmath>

namespace se {

void Mesh::draw() const {
    glBindVertexArray(vao);
    if(indexCount > 0) glDrawElements(primitive, indexCount, GL_UNSIGNED_INT, nullptr);
    else               glDrawArrays(primitive, 0, vertexCount);
    glBindVertexArray(0);
}

void Mesh::destroy(){
    if(ibo){ glDeleteBuffers(1, &ibo); ibo = 0; }
    if(vbo){ glDeleteBuffers(1, &vbo); vbo = 0; }
    if(vao){ glDeleteVertexArrays(1, &vao); vao = 0; }
    indexCount = vertexCount = 0;
}

static Mesh uploadIndexed(const std::vector<float>& verts, const std::vector<unsigned>& idx){
    Mesh m;
    glGenVertexArrays(1, &m.vao);
    glBindVertexArray(m.vao);
    glGenBuffers(1, &m.vbo);
    glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(verts.size()*sizeof(float)), verts.data(), GL_STATIC_DRAW);
    glGenBuffers(1, &m.ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(idx.size()*sizeof(unsigned)), idx.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3*sizeof(float), (void*)0);
    glBindVertexArray(0);
    m.indexCount = (GLsizei)idx.size();
    return m;
}

Mesh makeCubeSphere(int resolution){
    if(resolution < 2) resolution = 2;
    const int R = resolution;
    std::vector<float> verts;
    std::vector<unsigned> idx;

    // Six faces defined by an origin corner and two edge vectors.
    const vec3 faces[6][3] = {
        {{ 0, 0, 1}, { 1, 0, 0}, { 0, 1, 0}}, // +Z
        {{ 0, 0,-1}, {-1, 0, 0}, { 0, 1, 0}}, // -Z
        {{ 1, 0, 0}, { 0, 0,-1}, { 0, 1, 0}}, // +X
        {{-1, 0, 0}, { 0, 0, 1}, { 0, 1, 0}}, // -X
        {{ 0, 1, 0}, { 1, 0, 0}, { 0, 0,-1}}, // +Y
        {{ 0,-1, 0}, { 1, 0, 0}, { 0, 0, 1}}, // -Y
    };

    for(int f = 0; f < 6; f++){
        vec3 normal = faces[f][0];
        vec3 ax     = faces[f][1];
        vec3 ay     = faces[f][2];
        unsigned base = (unsigned)(verts.size() / 3);
        for(int j = 0; j < R; j++){
            for(int i = 0; i < R; i++){
                float u = (float)i / (R - 1) * 2.0f - 1.0f;
                float v = (float)j / (R - 1) * 2.0f - 1.0f;
                vec3 p { normal.x + ax.x*u + ay.x*v,
                         normal.y + ax.y*u + ay.y*v,
                         normal.z + ax.z*u + ay.z*v };
                // Spherify (Cube-to-sphere mapping for a more uniform grid).
                float x2=p.x*p.x, y2=p.y*p.y, z2=p.z*p.z;
                vec3 s { p.x*std::sqrt(1 - y2*0.5f - z2*0.5f + y2*z2/3.0f),
                         p.y*std::sqrt(1 - z2*0.5f - x2*0.5f + z2*x2/3.0f),
                         p.z*std::sqrt(1 - x2*0.5f - y2*0.5f + x2*y2/3.0f) };
                verts.push_back(s.x); verts.push_back(s.y); verts.push_back(s.z);
            }
        }
        for(int j = 0; j < R-1; j++){
            for(int i = 0; i < R-1; i++){
                unsigned a = base + j*R + i;
                unsigned b = base + j*R + i + 1;
                unsigned c = base + (j+1)*R + i;
                unsigned d = base + (j+1)*R + i + 1;
                idx.push_back(a); idx.push_back(c); idx.push_back(b);
                idx.push_back(b); idx.push_back(c); idx.push_back(d);
            }
        }
    }
    return uploadIndexed(verts, idx);
}

Mesh makeUVSphere(int rings, int sectors){
    if(rings < 2) rings = 2;
    if(sectors < 3) sectors = 3;
    std::vector<float> verts;
    std::vector<unsigned> idx;
    for(int r = 0; r <= rings; r++){
        double phi = PI * (double)r / rings;          // 0..pi
        double y = std::cos(phi), sr = std::sin(phi);
        for(int s = 0; s <= sectors; s++){
            double th = TAU * (double)s / sectors;
            double x = sr * std::cos(th), z = sr * std::sin(th);
            verts.push_back((float)x); verts.push_back((float)y); verts.push_back((float)z);
        }
    }
    int stride = sectors + 1;
    for(int r = 0; r < rings; r++){
        for(int s = 0; s < sectors; s++){
            unsigned a = r*stride + s;
            unsigned b = a + stride;
            idx.push_back(a); idx.push_back(b); idx.push_back(a+1);
            idx.push_back(a+1); idx.push_back(b); idx.push_back(b+1);
        }
    }
    return uploadIndexed(verts, idx);
}

Mesh makeCircleLine(int segments){
    if(segments < 3) segments = 3;
    std::vector<float> verts;
    for(int i = 0; i < segments; i++){
        double th = TAU * (double)i / segments;
        verts.push_back((float)std::cos(th)); verts.push_back(0.0f); verts.push_back((float)std::sin(th));
    }
    Mesh m;
    glGenVertexArrays(1, &m.vao);
    glBindVertexArray(m.vao);
    glGenBuffers(1, &m.vbo);
    glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(verts.size()*sizeof(float)), verts.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3*sizeof(float), (void*)0);
    glBindVertexArray(0);
    m.vertexCount = (GLsizei)segments;
    m.primitive = GL_LINE_LOOP;
    return m;
}

} // namespace se
