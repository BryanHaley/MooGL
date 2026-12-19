/*
 * Copyright (C) The MooGL Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 * mgl_reflect.cpp
 * MGL
 *
 * The program interface queries want GL's view of a program: array names
 * ending in [0], struct members spelled out, blocks named by block name, and
 * a note of which stages use what. glslang's reflection already speaks that
 * language, so each stage is linked on its own and the results are merged.
 */

#include "mgl_reflect.h"

#include <cctype>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <glslang/Include/Types.h>
#include <glslang/MachineIndependent/localintermediate.h>
#include <glslang/Public/ShaderLang.h>

extern "C" int mglOpaqueStructGLNameAt(const char *flat, const int *idx, char *out, size_t size);
extern "C" int mglOpaqueStructTakeSizes(char *flat, int *dims, int max);

// glslang's C interface keeps the C++ shader as the first thing in its handle
struct CShaderHandle {
    glslang::TShader *shader;
};

namespace {

const int kReflectOptions = EShReflectionStrictArraySuffix | EShReflectionBasicArraySuffix |
                            EShReflectionIntermediateIO | EShReflectionSeparateBuffers |
                            EShReflectionAllBlockVariables | EShReflectionUnwrapIOBlocks |
                            // a shared or std140 block is active even when the shader never reads it
                            EShReflectionSharedStd140SSBO | EShReflectionSharedStd140UBO;

// names MGL made up for itself
bool internalName(const std::string &name)
{
    bool prefix = (name.compare(0, 3, "mgl") == 0 || name.compare(0, 3, "Mgl") == 0) &&
                  name.size() > 3 && std::isupper((unsigned char)name[3]);

    return prefix || name.find("_mglsr") != std::string::npos;
}

MglResource blank()
{
    MglResource r;

    std::memset(&r, 0, sizeof(r));
    r.offset = -1;
    r.block_index = -1;
    r.array_stride = -1;
    r.matrix_stride = -1;
    r.top_level_size = 0;
    r.binding = -1;
    r.location = -1;
    r.atomic_buffer = -1;
    r.xfb_buffer = -1;
    r.xfb_offset = -1;

    return r;
}

// "Block[3]" -> 3, anything else -> 0
int elementOf(const std::string &name)
{
    if (name.empty() || name.back() != ']')
        return 0;

    size_t open = name.rfind('[');

    return open == std::string::npos ? 0 : std::atoi(name.c_str() + open + 1);
}

struct Kind {
    std::vector<std::string> names;
    std::vector<MglResource> res;
    std::map<std::string, int> index;

    // the resource by this name, added if new
    int find(const std::string &name, bool *added)
    {
        auto it = index.find(name);

        *added = it == index.end();

        if (!*added)
            return it->second;

        int at = (int)res.size();

        index[name] = at;
        names.push_back(name);
        res.push_back(blank());

        return at;
    }
};

// std140 lines a matrix's vectors up on 16 bytes; std430 lets a two-component
// vector sit on 8
void matrixLayout(const glslang::TType &member, const glslang::TType *block, MglResource &r)
{
    if (!member.isMatrix())
    {
        r.matrix_stride = 0;
        r.row_major = 0;
        return;
    }

    glslang::TLayoutMatrix m = member.getQualifier().layoutMatrix;

    if (m == glslang::ElmNone && block)
        m = block->getQualifier().layoutMatrix;

    bool row = m == glslang::ElmRowMajor;
    bool std430 = block && block->getQualifier().layoutPacking == glslang::ElpStd430;
    int n = row ? member.getMatrixCols() : member.getMatrixRows();
    int scalar = member.getBasicType() == glslang::EbtDouble ? 8 : 4;
    int stride = std430 ? (n == 2 ? 2 * scalar : 4 * scalar) : 4 * scalar;

    if (!std430 && stride < 16)
        stride = 16;

    r.matrix_stride = stride;
    r.row_major = row ? 1 : 0;
}

void addBlocks(Kind &kind, glslang::TProgram &prog, bool storage, int stage, std::vector<int> &local)
{
    int n = storage ? prog.getNumBufferBlocks() : prog.getNumUniformBlocks();
    bool any_stages = false;

    local.assign(n, -1);

    // glslang marks the elements of a block array a stage reads; when it has
    // marked none at all, every block counts
    for (int i = 0; i < n; i++)
        any_stages |= (storage ? prog.getBufferBlock(i) : prog.getUniformBlock(i)).stages != 0;

    for (int i = 0; i < n; i++)
    {
        const glslang::TObjectReflection &o = storage ? prog.getBufferBlock(i) : prog.getUniformBlock(i);

        if (internalName(o.name))
            continue;

        bool added;
        int at = kind.find(o.name, &added);
        MglResource &r = kind.res[at];

        if (added)
        {
            int binding = o.getBinding();

            r.binding = binding >= 0 ? binding + elementOf(o.name) : -1;
            r.data_size = o.size;
        }

        if (!any_stages || o.stages != 0)
            r.stages |= 1u << stage;

        local[i] = at;
    }
}

// A sampler that a struct uniform held, under its GL name: "s.a", or one
// "s[k].a" per element of an array of structs.
void addStructSampler(Kind &kind, const glslang::TObjectReflection &o)
{
    char flat[256], name[256];
    int dims[8], nd, levels, outer = 1, inner = 1;

    std::snprintf(flat, sizeof(flat), "%s", o.name.substr(0, o.name.find('[')).c_str());
    nd = mglOpaqueStructTakeSizes(flat, dims, 8);

    // without a size marker, the sizes are the type's, outermost first
    if (nd == 0 && o.getType() && o.getType()->isArray())
    {
        const glslang::TArraySizes *a = o.getType()->getArraySizes();

        for (int d = 0; d < a->getNumDims() && nd < 8; d++)
            dims[nd++] = a->getDimSize(d) > 0 ? a->getDimSize(d) : 1;
    }

    levels = mglOpaqueStructGLNameAt(flat, nullptr, name, sizeof(name));

    if (levels < 0 || levels > nd)
        return;

    for (int d = 0; d < nd; d++)
        (d < levels ? outer : inner) *= dims[d];

    for (int k = 0; k < outer; k++)
    {
        int idx[8], rest = k;
        bool added;

        for (int d = levels - 1; d >= 0; d--)
        {
            idx[d] = rest % dims[d];
            rest /= dims[d];
        }

        mglOpaqueStructGLNameAt(flat, idx, name, sizeof(name));

        MglResource &r = kind.res[kind.find(nd > levels ? std::string(name) + "[0]" : std::string(name), &added)];

        if (added)
        {
            r.type = (GLenum)o.glDefineType;
            r.array_size = inner;
        }

        r.stages |= (GLuint)o.stages;
    }
}

void addVariables(Kind &kind, glslang::TProgram &prog, bool storage, int stage,
                  const std::vector<int> &local)
{
    int n = storage ? prog.getNumBufferVariables() : prog.getNumUniformVariables();

    for (int i = 0; i < n; i++)
    {
        const glslang::TObjectReflection &o = storage ? prog.getBufferVariable(i) : prog.getUniform(i);
        const glslang::TType *type = o.getType();

        if (!storage && type && o.name.compare(0, 5, "mglS_") == 0)
        {
            addStructSampler(kind, o);
            continue;
        }

        if (internalName(o.name) || type == nullptr)
            continue;

        bool in_block = o.index >= 0 && o.index < (int)local.size();

        if (in_block && local[o.index] < 0)
            continue;

        bool added;
        int at = kind.find(o.name, &added);
        MglResource &r = kind.res[at];

        if (added)
        {
            r.type = (GLenum)o.glDefineType;
            r.array_size = o.size;

            if (in_block)
            {
                const glslang::TObjectReflection &b = storage ? prog.getBufferBlock(o.index)
                                                              : prog.getUniformBlock(o.index);

                r.block_index = local[o.index];
                r.offset = o.offset;
                r.array_stride = o.arrayStride;
                matrixLayout(*type, b.getType(), r);

                if (storage)
                {
                    // GL counts the top level only for an array of structures or
                    // of arrays, "s[0].a" or "v[0][0]": 1 and stride 0 for the rest,
                    // and size 0 when that array is unsized
                    std::string rel = o.name;
                    // an instance array's block is "Block[0]", its members "Block.x"
                    std::string prefix = b.name.substr(0, b.name.find('[')) + ".";

                    if (rel.compare(0, prefix.size(), prefix) == 0)
                        rel = rel.substr(prefix.size());

                    size_t dot = rel.find('.');
                    std::string top = rel.substr(0, dot);
                    bool aggregate = top.find('[') != std::string::npos &&
                                     (top.find("][") != std::string::npos || dot != std::string::npos);

                    r.top_level_size = !aggregate ? 1 : o.topLevelArraySize >= 0 ? o.topLevelArraySize : 1;
                    r.top_level_stride = aggregate ? o.topLevelArrayStride : 0;

                    // a runtime-sized array has no size of its own; in an
                    // array of arrays only the outermost can be, and what is
                    // listed is the innermost
                    // glslang also calls the innermost of a sized array of
                    // arrays implicitly sized, while giving its real size
                    if (type->isArray() && type->getArraySizes()->getNumDims() == 1 &&
                        o.name.find("][") == std::string::npos &&
                        (type->isUnsizedArray() || (type->isImplicitlySizedArray() && o.size <= 1)))
                        r.array_size = 0;
                }
            }
            else if (r.type == GL_UNSIGNED_INT_ATOMIC_COUNTER)
            {
                const glslang::TQualifier &q = type->getQualifier();

                r.binding = q.hasBinding() ? (int)q.layoutBinding : 0;
                r.offset = q.hasOffset() ? q.layoutOffset : 0;
                r.array_stride = type->isArray() ? 4 : 0;
                r.matrix_stride = 0;
            }
        }

        // a block member counts as used wherever its block is
        r.stages |= in_block ? 1u << stage : (GLuint)o.stages;
    }
}

// true when the word appears in the source on its own
bool mentions(const char *src, const char *word)
{
    size_t n = std::strlen(word);

    if (src == nullptr)
        return true;

    for (const char *at = std::strstr(src, word); at; at = std::strstr(at + 1, word))
    {
        bool left = at == src || !(std::isalnum((unsigned char)at[-1]) || at[-1] == '_');
        bool right = !(std::isalnum((unsigned char)at[n]) || at[n] == '_');

        if (left && right)
            return true;
    }

    return false;
}

// whether a plain variable's declaration carries a location of its own;
// glslang's location mapping fills in the rest
bool declaresLocation(const char *src, const std::string &name)
{
    size_t n = name.size();

    if (src == nullptr || n == 0)
        return true;

    for (const char *at = std::strstr(src, name.c_str()); at; at = std::strstr(at + 1, name.c_str()))
    {
        if ((at != src && (std::isalnum((unsigned char)at[-1]) || at[-1] == '_')) ||
            std::isalnum((unsigned char)at[n]) || at[n] == '_')
            continue;

        const char *stmt = at;

        while (stmt > src && stmt[-1] != ';' && stmt[-1] != '}' && stmt[-1] != '{')
            stmt--;

        std::string decl(stmt, at);

        if (decl.find("location") != std::string::npos)
            return true;
    }

    return false;
}

bool hasWord(const std::string &text, const char *word)
{
    size_t n = std::strlen(word);

    for (size_t at = text.find(word); at != std::string::npos; at = text.find(word, at + 1))
        if ((at == 0 || !(std::isalnum((unsigned char)text[at - 1]) || text[at - 1] == '_')) &&
            !(std::isalnum((unsigned char)text[at + n]) || text[at + n] == '_'))
            return true;

    return false;
}

// The qualifiers before an "in" or "out" interface block's name, and its
// member list. False when src does not declare it.
bool blockDeclaration(const char *src, const std::string &block, bool outputs, std::string *head, std::string *body)
{
    size_t n = block.size();

    if (src == nullptr || n == 0)
        return false;

    for (const char *at = std::strstr(src, block.c_str()); at; at = std::strstr(at + 1, block.c_str()))
    {
        if ((at != src && (std::isalnum((unsigned char)at[-1]) || at[-1] == '_')) ||
            std::isalnum((unsigned char)at[n]) || at[n] == '_')
            continue;

        const char *open = at + n;

        while (std::isspace((unsigned char)*open))
            open++;

        const char *close = *open == '{' ? std::strchr(open, '}') : nullptr;

        if (close == nullptr)
            continue;

        const char *stmt = at;

        while (stmt > src && stmt[-1] != ';' && stmt[-1] != '}' && stmt[-1] != '{')
            stmt--;

        std::string h(stmt, at);

        if (!hasWord(h, outputs ? "out" : "in"))
            continue;

        *head = h;
        *body = std::string(open, close);
        return true;
    }

    return false;
}

// The qualifiers before a plain "in" or "out" variable's name, such as a
// struct one whose members GL lists. False when src does not declare it.
bool variableDeclaration(const char *src, const std::string &var, bool outputs, std::string *head)
{
    size_t n = var.size();

    if (src == nullptr || n == 0)
        return false;

    for (const char *at = std::strstr(src, var.c_str()); at; at = std::strstr(at + 1, var.c_str()))
    {
        if ((at != src && (std::isalnum((unsigned char)at[-1]) || at[-1] == '_')) ||
            std::isalnum((unsigned char)at[n]) || at[n] == '_')
            continue;

        const char *stmt = at;

        while (stmt > src && stmt[-1] != ';' && stmt[-1] != '}' && stmt[-1] != '{')
            stmt--;

        std::string h(stmt, at);

        if (hasWord(h, outputs ? "out" : "in"))
        {
            *head = h;
            return true;
        }
    }

    return false;
}

// glslang lists every member of the built-in gl_PerVertex block; GL lists the
// ones the shader writes or reads
bool unusedBuiltin(const std::string &name, const char *src)
{
    static const char *members[] = { "gl_PointSize", "gl_ClipDistance", "gl_CullDistance", "gl_Position" };

    for (const char *m : members)
        if (name.find(m) != std::string::npos)
            return !mentions(src, m);

    return false;
}

void addPipe(Kind &kind, glslang::TProgram &prog, bool outputs, int stage, const char *src)
{
    int n = outputs ? prog.getNumPipeOutputs() : prog.getNumPipeInputs();

    for (int i = 0; i < n; i++)
    {
        const glslang::TObjectReflection &o = outputs ? prog.getPipeOutput(i) : prog.getPipeInput(i);
        const glslang::TType *type = o.getType();

        if (internalName(o.name) || type == nullptr || unusedBuiltin(o.name, src))
            continue;

        // GL 4.6 7.3.1.1 names a per-vertex array like any other array
        std::string name = o.name;

        bool added;
        int at = kind.find(name, &added);
        MglResource &r = kind.res[at];

        if (added)
        {
            const glslang::TQualifier &q = type->getQualifier();

            r.type = (GLenum)o.glDefineType;
            r.array_size = o.size > 0 ? o.size : 1;

            r.location = q.hasLocation() ? (int)q.layoutLocation : -1;

            // GL 4.6 7.3.1: an input or output between stages with no location qualifier has none
            bool vertex_in = !outputs && stage == EShLangVertex;
            bool fragment_out = outputs && stage == EShLangFragment;

            if (!vertex_in && !fragment_out && name.find('.') == std::string::npos &&
                name.compare(0, 3, "gl_") != 0 && !declaresLocation(src, name.substr(0, name.find('['))))
                r.location = -1;
            r.location_index = q.hasIndex() ? (int)q.layoutIndex : 0;
            r.component = q.hasComponent() ? (int)q.layoutComponent : 0;
            r.per_patch = q.patch ? 1 : 0;

            // a block member takes patch and location from its block's declaration
            std::string head, body;

            if (name.find('.') != std::string::npos && name.compare(0, 3, "gl_") != 0 &&
                blockDeclaration(src, name.substr(0, name.find_first_of(".[")), outputs, &head, &body))
            {
                if (hasWord(head, "patch"))
                    r.per_patch = 1;
                if (!vertex_in && !fragment_out && !hasWord(head, "location") && !hasWord(body, "location"))
                    r.location = -1;
            }
            else if (name.find('.') != std::string::npos && name.compare(0, 3, "gl_") != 0 &&
                     variableDeclaration(src, name.substr(0, name.find_first_of(".[")), outputs, &head))
            {
                if (hasWord(head, "patch"))
                    r.per_patch = 1;
                if (!vertex_in && !fragment_out && !hasWord(head, "location"))
                    r.location = -1;
            }
            r.xfb_buffer = q.hasXfbBuffer() ? (int)q.layoutXfbBuffer : -1;
            r.xfb_offset = q.hasXfbOffset() ? (int)q.layoutXfbOffset : -1;
        }

        r.stages |= 1u << stage;
    }
}

void emit(Kind &kind, MglResourceTable *out, int k)
{
    out->count[k] = (GLint)kind.res.size();
    out->list[k] = (MglResource *)std::calloc(kind.res.size() ? kind.res.size() : 1, sizeof(MglResource));

    for (size_t i = 0; i < kind.res.size(); i++)
    {
        out->list[k][i] = kind.res[i];
        out->list[k][i].name = strdup(kind.names[i].c_str());
    }
}

// every variable of a block or buffer, in index order
void listMembers(MglResourceTable *out, int block_kind, int var_kind)
{
    for (GLint b = 0; b < out->count[block_kind]; b++)
    {
        MglResource &block = out->list[block_kind][b];
        std::vector<GLint> members;

        // the elements of a block array, "Block[0]" and "Block[1]", hold the same variables
        std::string base = block.name ? block.name : "";

        base = base.substr(0, base.find('['));

        for (GLint v = 0; v < out->count[var_kind]; v++)
        {
            MglResource &var = out->list[var_kind][v];
            bool mine = block_kind == MGL_RES_ATOMIC_BUFFER ? var.atomic_buffer == b : var.block_index == b;

            if (!mine && block_kind != MGL_RES_ATOMIC_BUFFER && var.block_index >= 0 &&
                var.block_index < out->count[block_kind])
            {
                const char *owner = out->list[block_kind][var.block_index].name;
                std::string other = owner ? owner : "";

                mine = other.find('[') != std::string::npos && base == other.substr(0, other.find('['));
            }

            if (mine)
                members.push_back(v);
        }

        block.num_active = (GLint)members.size();
        block.active = (GLint *)std::calloc(members.size() ? members.size() : 1, sizeof(GLint));

        for (size_t m = 0; m < members.size(); m++)
            block.active[m] = members[m];
    }
}

}

extern "C" bool mglReflectProgram(void *const *shaders, const char *const *sources, int stage_count,
                                  MglResourceTable *out)
{
    Kind kinds[MGL_RES_KINDS];
    int first = -1, last = -1, capture = -1;

    std::memset(out, 0, sizeof(*out));

    // GL's pipeline order is glslang's stage order, compute aside
    for (int s = 0; s < stage_count; s++)
    {
        if (shaders[s] == nullptr)
            continue;

        if (first < 0)
            first = s;

        last = s;

        if (s != EShLangFragment && s != EShLangCompute)
            capture = s;
    }

    if (first < 0)
        return false;

    for (int s = 0; s < stage_count; s++)
    {
        if (shaders[s] == nullptr)
            continue;

        glslang::TShader *shader = ((CShaderHandle *)shaders[s])->shader;
        glslang::TProgram prog;

        if (shader == nullptr)
            continue;

        prog.addShader(shader);

        if (!prog.link(EShMsgDefault) || !prog.buildReflection(kReflectOptions))
            continue;

        std::vector<int> ub, sb;

        addBlocks(kinds[MGL_RES_UNIFORM_BLOCK], prog, false, s, ub);
        addBlocks(kinds[MGL_RES_STORAGE_BLOCK], prog, true, s, sb);
        addVariables(kinds[MGL_RES_UNIFORM], prog, false, s, ub);
        addVariables(kinds[MGL_RES_BUFFER_VARIABLE], prog, true, s, sb);

        if (s == first)
            addPipe(kinds[MGL_RES_PROGRAM_INPUT], prog, false, s, sources[s]);

        if (s == last)
            addPipe(kinds[MGL_RES_PROGRAM_OUTPUT], prog, true, s, sources[s]);

        // what transform feedback records counts as used, even if nothing reads it
        if (s == capture)
        {
            glslang::TProgram all;

            all.addShader(shader);

            if (all.link(EShMsgDefault) && all.buildReflection(kReflectOptions | EShReflectionAllIOVariables))
                addPipe(kinds[MGL_RES_CAPTURE_SOURCE], all, true, s, nullptr);
        }
    }

    // the buffers the capture source's xfb qualifiers name, in buffer order
    {
        Kind &src = kinds[MGL_RES_CAPTURE_SOURCE];
        std::map<int, std::vector<int>> by_buffer;

        for (size_t v = 0; v < src.res.size(); v++)
            if (src.res[v].xfb_offset >= 0)
                by_buffer[src.res[v].xfb_buffer >= 0 ? src.res[v].xfb_buffer : 0].push_back((int)v);

        for (auto &entry : by_buffer)
        {
            MglResource buffer = blank();

            buffer.binding = entry.first;
            kinds[MGL_RES_XFB_BUFFER].res.push_back(buffer);
            kinds[MGL_RES_XFB_BUFFER].names.push_back(std::string());
        }
    }

    // atomic counters live in buffers named only by their binding
    {
        Kind &uniforms = kinds[MGL_RES_UNIFORM];
        std::map<int, std::vector<int>> by_binding;

        for (size_t u = 0; u < uniforms.res.size(); u++)
            if (uniforms.res[u].type == GL_UNSIGNED_INT_ATOMIC_COUNTER)
                by_binding[uniforms.res[u].binding].push_back((int)u);

        for (auto &entry : by_binding)
        {
            MglResource buffer = blank();
            int at = (int)kinds[MGL_RES_ATOMIC_BUFFER].res.size();

            buffer.binding = entry.first;

            for (int u : entry.second)
            {
                MglResource &r = uniforms.res[u];
                int end = r.offset + 4 * (r.array_size > 0 ? r.array_size : 1);

                if (end > buffer.data_size)
                    buffer.data_size = end;

                buffer.stages |= r.stages;
                r.atomic_buffer = at;
            }

            kinds[MGL_RES_ATOMIC_BUFFER].res.push_back(buffer);
            kinds[MGL_RES_ATOMIC_BUFFER].names.push_back(std::string());
        }
    }

    for (int k = 0; k < MGL_RES_KINDS; k++)
        emit(kinds[k], out, k);

    listMembers(out, MGL_RES_UNIFORM_BLOCK, MGL_RES_UNIFORM);
    listMembers(out, MGL_RES_STORAGE_BLOCK, MGL_RES_BUFFER_VARIABLE);
    listMembers(out, MGL_RES_ATOMIC_BUFFER, MGL_RES_UNIFORM);

    return true;
}

extern "C" void mglFreeResourceTable(MglResourceTable *table)
{
    if (table == nullptr)
        return;

    for (int k = 0; k < MGL_RES_KINDS; k++)
    {
        for (GLint i = 0; i < table->count[k]; i++)
        {
            std::free(table->list[k][i].name);
            std::free(table->list[k][i].active);
        }

        std::free(table->list[k]);
    }

    std::memset(table, 0, sizeof(*table));
}

namespace {

int scalarBytes(const glslang::TType &t)
{
    return t.getBasicType() == glslang::EbtDouble ? 8 : 4;
}

int bytesOf(const glslang::TType &t);

// struct members sit on their own scalar size, one after another
int structBytes(const glslang::TType &t)
{
    int off = 0, worst = 4;

    for (const glslang::TTypeLoc &m : *t.getStruct())
    {
        int align = scalarBytes(*m.type);

        off = (off + align - 1) / align * align + bytesOf(*m.type);

        if (align > worst)
            worst = align;
    }

    return off;
}

int bytesOf(const glslang::TType &t)
{
    if (t.isArray())
    {
        glslang::TType elem(t, 0);

        return t.getOuterArraySize() * bytesOf(elem);
    }

    if (t.isStruct())
        return structBytes(t);

    int n = t.isMatrix() ? t.getMatrixCols() * t.getMatrixRows() : t.getVectorSize();

    return n * scalarBytes(t);
}

char kindOf(const glslang::TType &t)
{
    switch (t.getBasicType())
    {
        case glslang::EbtDouble: return 'd';
        case glslang::EbtInt:    return 'i';
        case glslang::EbtUint:   return 'u';
        case glslang::EbtBool:   return 'b';
        default:                 return 'f';
    }
}

void flatten(const glslang::TType &t, const std::string &expr, int offset, int buffer,
             std::vector<MglXfbItem> &out)
{
    if (t.isArray())
    {
        glslang::TType elem(t, 0);
        int step = bytesOf(elem);

        for (int i = 0; i < t.getOuterArraySize(); i++)
            flatten(elem, expr + "[" + std::to_string(i) + "]", offset + i * step, buffer, out);

        return;
    }

    if (t.isStruct())
    {
        int off = offset;

        for (const glslang::TTypeLoc &m : *t.getStruct())
        {
            int align = scalarBytes(*m.type);

            off = (off + align - 1) / align * align;
            flatten(*m.type, expr + "." + m.type->getFieldName().c_str(), off, buffer, out);
            off += bytesOf(*m.type);
        }

        return;
    }

    MglXfbItem item;

    std::memset(&item, 0, sizeof(item));
    std::snprintf(item.expr, sizeof(item.expr), "%s", expr.c_str());
    item.buffer = buffer;
    item.offset = offset;
    item.kind = kindOf(t);
    item.components = t.isMatrix() ? t.getMatrixCols() * t.getMatrixRows() : t.getVectorSize();
    item.rows = t.isMatrix() ? t.getMatrixRows() : 0;
    out.push_back(item);
}

}

extern "C" int mglXfbLayout(void *shader, MglXfbItem *items, int max_items, GLint *stride_bytes, int max_buffers)
{
    for (int b = 0; b < max_buffers; b++)
        stride_bytes[b] = 0;

    if (shader == nullptr || ((CShaderHandle *)shader)->shader == nullptr)
        return 0;

    const glslang::TIntermediate *interm = ((CShaderHandle *)shader)->shader->getIntermediate();

    if (interm == nullptr || interm->getTreeRoot() == nullptr)
        return 0;

    glslang::TIntermAggregate *root = interm->getTreeRoot()->getAsAggregate();

    if (root == nullptr)
        return 0;

    glslang::TIntermAggregate *linker = nullptr;

    for (TIntermNode *n : root->getSequence())
    {
        glslang::TIntermAggregate *a = n->getAsAggregate();

        if (a && a->getOp() == glslang::EOpLinkerObjects)
            linker = a;
    }

    if (linker == nullptr)
        return 0;

    std::vector<MglXfbItem> found;
    std::vector<int> ends(max_buffers, 0);
    bool doubles = false;

    for (TIntermNode *n : linker->getSequence())
    {
        glslang::TIntermSymbol *sym = n->getAsSymbolNode();

        if (sym == nullptr || sym->getQualifier().storage != glslang::EvqVaryingOut)
            continue;

        const glslang::TType &type = sym->getType();
        const glslang::TQualifier &q = type.getQualifier();
        std::string name = sym->getName().c_str();
        size_t before = found.size();

        if (type.getBasicType() == glslang::EbtBlock)
        {
            bool anonymous = name.compare(0, 5, "anon@") == 0;
            // an array of blocks repeats the members, one block's size apart
            int elems = type.isArray() ? type.getOuterArraySize() : 1;
            int block_bytes = 0;

            if (type.isArray() && type.getArraySizes()->getNumDims() > 1)
                continue;

            for (int e = 0; e < elems; e++)
            {
                std::string inst = name + (type.isArray() ? "[" + std::to_string(e) + "]" : "");
                size_t first = found.size();

                for (const glslang::TTypeLoc &m : *type.getStruct())
                {
                    const glslang::TQualifier &mq = m.type->getQualifier();

                    if (!mq.hasXfbOffset())
                        continue;

                    std::string field = m.type->getFieldName().c_str();
                    int buffer = mq.hasXfbBuffer() ? (int)mq.layoutXfbBuffer
                               : q.hasXfbBuffer() ? (int)q.layoutXfbBuffer : 0;

                    flatten(*m.type, anonymous ? field : inst + "." + field,
                            (int)mq.layoutXfbOffset + e * block_bytes, buffer, found);
                }

                if (e == 0)
                {
                    bool wide = false;

                    for (size_t i = first; i < found.size(); i++)
                    {
                        int end = found[i].offset + found[i].components * (found[i].kind == 'd' ? 8 : 4);

                        block_bytes = end > block_bytes ? end : block_bytes;
                        wide = wide || found[i].kind == 'd';
                    }

                    if (first < found.size())
                        block_bytes -= found[first].offset;
                    if (wide)
                        block_bytes = (block_bytes + 7) / 8 * 8;
                }
            }
        }
        else if (q.hasXfbOffset())
        {
            flatten(type, name, (int)q.layoutXfbOffset, q.hasXfbBuffer() ? (int)q.layoutXfbBuffer : 0, found);
        }

        for (size_t i = before; i < found.size(); i++)
        {
            MglXfbItem &it = found[i];
            int size = it.components * (it.kind == 'd' ? 8 : 4);

            if (it.buffer < 0 || it.buffer >= max_buffers)
                return -1;

            if (it.offset + size > ends[it.buffer])
                ends[it.buffer] = it.offset + size;

            doubles = doubles || it.kind == 'd';
        }
    }

    if ((int)found.size() > max_items)
        return -1;

    for (int b = 0; b < max_buffers; b++)
    {
        unsigned declared = interm->getXfbStride(b);

        if (declared != glslang::TQualifier::layoutXfbStrideEnd)
            stride_bytes[b] = (GLint)declared;
        else if (ends[b])
            stride_bytes[b] = doubles ? (ends[b] + 7) / 8 * 8 : (ends[b] + 3) / 4 * 4;
    }

    for (size_t i = 0; i < found.size(); i++)
        items[i] = found[i];

    return (int)found.size();
}

static bool locationFits(const glslang::TType &t, int location, int max, EShLanguage stage,
                         const char *name, const char *dir, char *msg, size_t n)
{
    glslang::TType element(t, 0);
    int size = (t.isArray() && t.getQualifier().isArrayedIo(stage))
                   ? glslang::TIntermediate::computeTypeLocationSize(element, stage)
                   : glslang::TIntermediate::computeTypeLocationSize(t, stage);

    if (location + size <= max)
        return true;

    std::snprintf(msg, n, "ERROR: %s %s: location %d is past the last %s location (%d)\n",
                  dir, name, location, dir, max - 1);
    return false;
}

extern "C" bool mglVaryingLocationsFit(void *shader, int max_in, int max_out, char *msg, size_t n)
{
    if (shader == nullptr || ((CShaderHandle *)shader)->shader == nullptr)
        return true;

    const glslang::TIntermediate *interm = ((CShaderHandle *)shader)->shader->getIntermediate();

    if (interm == nullptr || interm->getTreeRoot() == nullptr)
        return true;

    glslang::TIntermAggregate *root = interm->getTreeRoot()->getAsAggregate();

    if (root == nullptr)
        return true;

    EShLanguage stage = interm->getStage();

    for (TIntermNode *n0 : root->getSequence())
    {
        glslang::TIntermAggregate *a = n0->getAsAggregate();

        if (a == nullptr || a->getOp() != glslang::EOpLinkerObjects)
            continue;

        for (TIntermNode *node : a->getSequence())
        {
            glslang::TIntermSymbol *sym = node->getAsSymbolNode();

            if (sym == nullptr)
                continue;

            const glslang::TType &t = sym->getType();
            const glslang::TQualifier &q = t.getQualifier();
            int max;
            const char *dir;

            if (q.storage == glslang::EvqVaryingIn && stage != EShLangVertex)
                max = max_in, dir = "input";
            else if (q.storage == glslang::EvqVaryingOut && stage != EShLangFragment)
                max = max_out, dir = "output";
            else
                continue;

            if (max <= 0 || q.builtIn != glslang::EbvNone)
                continue;

            if (q.hasLocation())
            {
                if (!locationFits(t, q.layoutLocation, max, stage, sym->getName().c_str(), dir, msg, n))
                    return false;
            }
            else if (t.isStruct() && t.getBasicType() == glslang::EbtBlock)
            {
                for (const glslang::TTypeLoc &m : *t.getStruct())
                {
                    const glslang::TQualifier &mq = m.type->getQualifier();

                    if (mq.hasLocation() &&
                        !locationFits(*m.type, mq.layoutLocation, max, stage,
                                      m.type->getFieldName().c_str(), dir, msg, n))
                        return false;
                }
            }
        }
    }

    return true;
}

// glslang checks sampler and atomic counter bindings against the limits but
// not those of uniform blocks, storage blocks or images; GL wants a binding
// past the end refused at compile time, counting every element of an array.
extern "C" bool mglBindingsFit(void *shader, int max_ubo, int max_ssbo, int max_image, char *msg, size_t n)
{
    if (shader == nullptr || ((CShaderHandle *)shader)->shader == nullptr)
        return true;

    const glslang::TIntermediate *interm = ((CShaderHandle *)shader)->shader->getIntermediate();

    if (interm == nullptr || interm->getTreeRoot() == nullptr)
        return true;

    glslang::TIntermAggregate *root = interm->getTreeRoot()->getAsAggregate();

    if (root == nullptr)
        return true;

    for (TIntermNode *n0 : root->getSequence())
    {
        glslang::TIntermAggregate *a = n0->getAsAggregate();

        if (a == nullptr || a->getOp() != glslang::EOpLinkerObjects)
            continue;

        for (TIntermNode *node : a->getSequence())
        {
            glslang::TIntermSymbol *sym = node->getAsSymbolNode();

            if (sym == nullptr)
                continue;

            const glslang::TType &t = sym->getType();
            const glslang::TQualifier &q = t.getQualifier();
            int max = 0, extent = 1;
            const char *what;

            if (!q.hasBinding())
                continue;

            if (t.getBasicType() == glslang::EbtBlock && q.storage == glslang::EvqUniform)
                max = max_ubo, what = "uniform block";
            else if (t.getBasicType() == glslang::EbtBlock && q.storage == glslang::EvqBuffer)
                max = max_ssbo, what = "storage block";
            else if (t.getBasicType() == glslang::EbtSampler && t.getSampler().isImage())
                max = max_image, what = "image";
            else
                continue;

            if (max <= 0)
                continue;

            if (t.isArray() && t.getArraySizes()->getCumulativeSize() > 0)
                extent = t.getArraySizes()->getCumulativeSize();

            if ((long long)q.layoutBinding + extent > max)
            {
                snprintf(msg, n, "%s %s: binding %d with %d element%s is past the limit of %d",
                         what, sym->getName().c_str(), (int)q.layoutBinding, extent,
                         extent == 1 ? "" : "s", max);
                return false;
            }
        }
    }

    return true;
}

// Relaxed parsing throws away a uniform's initializer, so the stage is parsed
// again under plain GL rules just to read those constant values back.
static bool hasUniformInitializer(const char *src)
{
    for (const char *p = src; (p = std::strstr(p, "uniform")) != nullptr; p += 7)
    {
        bool word = (p == src || !(std::isalnum((unsigned char)p[-1]) || p[-1] == '_')) &&
                    !(std::isalnum((unsigned char)p[7]) || p[7] == '_');

        if (!word)
            continue;

        for (const char *q = p + 7; *q && *q != ';' && *q != '{'; q++)
            if (*q == '=')
                return true;
    }

    return false;
}

static char initKind(glslang::TBasicType t)
{
    switch (t)
    {
        case glslang::EbtFloat:  return 'f';
        case glslang::EbtDouble: return 'd';
        case glslang::EbtInt:    return 'i';
        case glslang::EbtUint:   return 'u';
        case glslang::EbtBool:   return 'b';
        default:                 return 0;
    }
}

static void addInitializers(const glslang::TType &t, const std::string &name,
                            const glslang::TConstUnionArray &values, int &at,
                            std::vector<MglUniformInit> &out)
{
    if (t.isArray())
    {
        glslang::TType element(t, 0);
        int n = t.getOuterArraySize();

        for (int k = 0; k < n; k++)
            addInitializers(element, name + "[" + std::to_string(k) + "]", values, at, out);

        return;
    }

    if (t.isStruct())
    {
        for (const glslang::TTypeLoc &m : *t.getStruct())
            addInitializers(*m.type, name + "." + m.type->getFieldName().c_str(), values, at, out);

        return;
    }

    MglUniformInit init;
    int n = t.computeNumComponents();

    std::memset(&init, 0, sizeof(init));
    init.kind = initKind(t.getBasicType());
    init.cols = t.isMatrix() ? t.getMatrixCols() : t.getVectorSize();
    init.rows = t.isMatrix() ? t.getMatrixRows() : 0;

    for (int c = 0; c < n && c < 16 && at + c < values.size(); c++)
    {
        const glslang::TConstUnion &v = values[at + c];

        switch (v.getType())
        {
            case glslang::EbtFloat:
            case glslang::EbtDouble: init.values[c] = v.getDConst(); break;
            case glslang::EbtInt:    init.values[c] = v.getIConst(); break;
            case glslang::EbtUint:   init.values[c] = v.getUConst(); break;
            case glslang::EbtBool:   init.values[c] = v.getBConst() ? 1 : 0; break;
            default: break;
        }
    }

    at += n;

    if (init.kind && n <= 16 && name.size() < sizeof(init.name))
    {
        std::strcpy(init.name, name.c_str());
        out.push_back(init);
    }
}

extern "C" int mglUniformInitializers(void *shader, const char *source, const void *resource,
                                      MglUniformInit *out, int max)
{
    if (shader == nullptr || source == nullptr || resource == nullptr ||
        ((CShaderHandle *)shader)->shader == nullptr || !hasUniformInitializer(source))
        return 0;

    const glslang::TShader *compiled = ((CShaderHandle *)shader)->shader;
    const glslang::TIntermediate *old = compiled->getIntermediate();

    if (old == nullptr)
        return 0;

    glslang::TShader strict(old->getStage());

    strict.setStrings(&source, 1);

    if (!strict.parse((const TBuiltInResource *)resource, old->getVersion(), old->getProfile(),
                      false, false, EShMsgDefault))
        return 0;

    const glslang::TIntermediate *interm = strict.getIntermediate();
    glslang::TIntermAggregate *root = interm && interm->getTreeRoot() ? interm->getTreeRoot()->getAsAggregate() : nullptr;
    std::vector<MglUniformInit> found;

    if (root == nullptr)
        return 0;

    for (TIntermNode *n : root->getSequence())
    {
        glslang::TIntermAggregate *linker = n->getAsAggregate();

        if (linker == nullptr || linker->getOp() != glslang::EOpLinkerObjects)
            continue;

        for (TIntermNode *obj : linker->getSequence())
        {
            glslang::TIntermSymbol *sym = obj->getAsSymbolNode();
            int at = 0;

            if (sym == nullptr || sym->getQualifier().storage != glslang::EvqUniform ||
                sym->getConstArray().empty() || sym->getType().getBasicType() == glslang::EbtBlock)
                continue;

            addInitializers(sym->getType(), sym->getName().c_str(), sym->getConstArray(), at, found);
        }
    }

    int count = 0;

    for (const MglUniformInit &init : found)
        if (count < max)
            out[count++] = init;

    return count;
}
