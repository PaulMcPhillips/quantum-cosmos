// OpenGL 4.5 function loader. Windows gives only OpenGL 1.1 directly, thus the program must ask the
// driver for the address of each newer function.
#pragma once
#define GL_GLEXT_PROTOTYPES_OFF
#ifndef APIENTRY
#define APIENTRY __stdcall
#define QC_UNDEF_APIENTRY
#endif
#include "../../third_party/glcorearb.h"
// Each line: pointer type, function name.
#define QC_GL_FUNCTIONS(X)                                                                                                   \
    X(PFNGLCLEARPROC, glClear)                                                                                               \
    X(PFNGLCLEARCOLORPROC, glClearColor)                                                                                     \
    X(PFNGLCLEARDEPTHPROC, glClearDepth) X(PFNGLENABLEPROC, glEnable) X(PFNGLDISABLEPROC, glDisable) X(                      \
        PFNGLBLENDFUNCPROC,                                                                                                  \
        glBlendFunc) X(PFNGLDEPTHFUNCPROC,                                                                                   \
                       glDepthFunc) X(PFNGLDEPTHMASKPROC,                                                                    \
                                      glDepthMask) X(PFNGLVIEWPORTPROC,                                                      \
                                                     glViewport) X(PFNGLGETSTRINGPROC,                                       \
                                                                   glGetString) X(PFNGLGETERRORPROC,                         \
                                                                                  glGetError)                                \
        X(PFNGLREADPIXELSPROC, glReadPixels) X(PFNGLPIXELSTOREIPROC, glPixelStorei) X(                                       \
            PFNGLDRAWARRAYSPROC,                                                                                             \
            glDrawArrays) X(PFNGLDRAWARRAYSINSTANCEDPROC,                                                                    \
                            glDrawArraysInstanced) X(PFNGLDRAWELEMENTSPROC,                                                  \
                                                     glDrawElements) X(PFNGLCREATESHADERPROC,                                \
                                                                       glCreateShader)                                       \
            X(PFNGLSHADERSOURCEPROC, glShaderSource) X(PFNGLCOMPILESHADERPROC, glCompileShader) X(                           \
                PFNGLGETSHADERIVPROC,                                                                                        \
                glGetShaderiv) X(PFNGLGETSHADERINFOLOGPROC,                                                                  \
                                 glGetShaderInfoLog) X(PFNGLDELETESHADERPROC,                                                \
                                                       glDeleteShader) X(PFNGLCREATEPROGRAMPROC,                             \
                                                                         glCreateProgram)                                    \
                X(PFNGLATTACHSHADERPROC, glAttachShader) X(PFNGLLINKPROGRAMPROC, glLinkProgram) X(                           \
                    PFNGLGETPROGRAMIVPROC,                                                                                   \
                    glGetProgramiv) X(PFNGLGETPROGRAMINFOLOGPROC,                                                            \
                                      glGetProgramInfoLog) X(PFNGLUSEPROGRAMPROC,                                            \
                                                             glUseProgram) X(PFNGLDELETEPROGRAMPROC,                         \
                                                                             glDeleteProgram)                                \
                    X(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation) X(                                                  \
                        PFNGLPROGRAMUNIFORM1IPROC,                                                                           \
                        glProgramUniform1i) X(PFNGLPROGRAMUNIFORM1FPROC,                                                     \
                                              glProgramUniform1f) X(PFNGLPROGRAMUNIFORM2FPROC,                               \
                                                                    glProgramUniform2f)                                      \
                        X(PFNGLPROGRAMUNIFORM3FPROC, glProgramUniform3f) X(                                                  \
                            PFNGLPROGRAMUNIFORM4FPROC,                                                                       \
                            glProgramUniform4f) X(PFNGLPROGRAMUNIFORM4FVPROC,                                                \
                                                  glProgramUniform4fv) X(PFNGLPROGRAMUNIFORMMATRIX3FVPROC,                   \
                                                                         glProgramUniformMatrix3fv)                          \
                            X(PFNGLPROGRAMUNIFORMMATRIX4FVPROC, glProgramUniformMatrix4fv) X(                                \
                                PFNGLCREATEBUFFERSPROC,                                                                      \
                                glCreateBuffers) X(PFNGLDELETEBUFFERSPROC,                                                   \
                                                   glDeleteBuffers) X(PFNGLNAMEDBUFFERDATAPROC,                              \
                                                                      glNamedBufferData)                                     \
                                X(PFNGLNAMEDBUFFERSUBDATAPROC, glNamedBufferSubData) X(                                      \
                                    PFNGLGETNAMEDBUFFERSUBDATAPROC,                                                          \
                                    glGetNamedBufferSubData) X(PFNGLBINDBUFFERBASEPROC,                                      \
                                                               glBindBufferBase) X(PFNGLCREATEVERTEXARRAYSPROC,              \
                                                                                   glCreateVertexArrays)                     \
                                    X(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray) X(                                        \
                                        PFNGLENABLEVERTEXARRAYATTRIBPROC,                                                    \
                                        glEnableVertexArrayAttrib) X(PFNGLVERTEXARRAYATTRIBFORMATPROC,                       \
                                                                     glVertexArrayAttribFormat)                              \
                                        X(PFNGLVERTEXARRAYATTRIBBINDINGPROC, glVertexArrayAttribBinding) X(                  \
                                            PFNGLVERTEXARRAYVERTEXBUFFERPROC,                                                \
                                            glVertexArrayVertexBuffer) X(PFNGLVERTEXARRAYBINDINGDIVISORPROC,                 \
                                                                         glVertexArrayBindingDivisor)                        \
                                            X(PFNGLCREATETEXTURESPROC, glCreateTextures) X(                                  \
                                                PFNGLDELETETEXTURESPROC,                                                     \
                                                glDeleteTextures) X(PFNGLTEXTURESTORAGE1DPROC,                               \
                                                                    glTextureStorage1D)                                      \
                                                X(PFNGLTEXTURESTORAGE2DPROC, glTextureStorage2D) X(                          \
                                                    PFNGLTEXTURESTORAGE3DPROC,                                               \
                                                    glTextureStorage3D) X(PFNGLTEXTURESUBIMAGE1DPROC,                        \
                                                                          glTextureSubImage1D)                               \
                                                    X(PFNGLTEXTURESUBIMAGE2DPROC, glTextureSubImage2D) X(                    \
                                                        PFNGLTEXTURESUBIMAGE3DPROC,                                          \
                                                        glTextureSubImage3D) X(PFNGLTEXTUREPARAMETERIPROC,                   \
                                                                               glTextureParameteri)                          \
                                                        X(PFNGLTEXTUREPARAMETERFPROC, glTextureParameterf) X(                \
                                                            PFNGLGENERATETEXTUREMIPMAPPROC,                                  \
                                                            glGenerateTextureMipmap) X(PFNGLBINDTEXTUREUNITPROC,             \
                                                                                       glBindTextureUnit)                    \
                                                            X(PFNGLCREATEFRAMEBUFFERSPROC, glCreateFramebuffers) X(          \
                                                                PFNGLDELETEFRAMEBUFFERSPROC,                                 \
                                                                glDeleteFramebuffers)                                        \
                                                                X(PFNGLNAMEDFRAMEBUFFERTEXTUREPROC,                          \
                                                                  glNamedFramebufferTexture)                                 \
                                                                    X(PFNGLBINDFRAMEBUFFERPROC,                              \
                                                                      glBindFramebuffer)                                     \
                                                                        X(PFNGLCHECKNAMEDFRAMEBUFFERSTATUSPROC,              \
                                                                          glCheckNamedFramebufferStatus)                     \
                                                                            X(PFNGLCLIPCONTROLPROC,                          \
                                                                              glClipControl)                                 \
                                                                                X(PFNGLDISPATCHCOMPUTEPROC,                  \
                                                                                  glDispatchCompute)                         \
                                                                                    X(PFNGLMEMORYBARRIERPROC,                \
                                                                                      glMemoryBarrier)                       \
                                                                                        X(PFNGLFINISHPROC,                   \
                                                                                          glFinish)                          \
                                                                                            X(PFNGLDEBUGMESSAGECALLBACKPROC, \
                                                                                              glDebugMessageCallback)
#define X(type, name) extern type name;
QC_GL_FUNCTIONS(X)
#undef X

namespace qc {
bool loadGl(void *(*getAddress)(const char *));
}
