#include "StarRenderer_opengl.hpp"
#include "StarJsonExtra.hpp"
#include "StarCasting.hpp"
#include "StarLogging.hpp"

namespace Star {

size_t const MultiTextureCount = 4;

char const* DefaultVertexShader = R"SHADER(
#version 140

uniform vec2 textureSize0;
uniform vec2 textureSize1;
uniform vec2 textureSize2;
uniform vec2 textureSize3;
uniform vec2 screenSize;
uniform mat3 vertexTransform;

in vec2 vertexPosition;
in vec4 vertexColor;
in vec2 vertexTextureCoordinate;
in int vertexData;

out vec2 fragmentTextureCoordinate;
flat out int fragmentTextureIndex;
out vec4 fragmentColor;

void main() {
  vec2 screenPosition = (vertexTransform * vec3(vertexPosition, 1.0)).xy;
  gl_Position = vec4(screenPosition / screenSize * 2.0 - 1.0, 0.0, 1.0);
  if (((vertexData >> 3) & 0x1) == 1)
    screenPosition.x = round(screenPosition.x);
  if (((vertexData >> 4) & 0x1) == 1)
    screenPosition.y = round(screenPosition.y);
  int vertexTextureIndex = vertexData & 0x3;
  if (vertexTextureIndex == 3)
    fragmentTextureCoordinate = vertexTextureCoordinate / textureSize3;
  else if (vertexTextureIndex == 2)
    fragmentTextureCoordinate = vertexTextureCoordinate / textureSize2;
  else if (vertexTextureIndex == 1)
    fragmentTextureCoordinate = vertexTextureCoordinate / textureSize1;
  else
    fragmentTextureCoordinate = vertexTextureCoordinate / textureSize0;

  fragmentTextureIndex = vertexTextureIndex;
  fragmentColor = vertexColor;
}
)SHADER";

char const* DefaultFragmentShader = R"SHADER(
#version 140

uniform sampler2D texture0;
uniform sampler2D texture1;
uniform sampler2D texture2;
uniform sampler2D texture3;

in vec2 fragmentTextureCoordinate;
flat in int fragmentTextureIndex;
in vec4 fragmentColor;

out vec4 outColor;

void main() {
  vec4 texColor;
  if (fragmentTextureIndex == 3)
    texColor = texture(texture3, fragmentTextureCoordinate);
  else if (fragmentTextureIndex == 2)
    texColor = texture(texture2, fragmentTextureCoordinate);
  else if (fragmentTextureIndex == 1)
    texColor = texture(texture1, fragmentTextureCoordinate);
  else
    texColor = texture(texture0, fragmentTextureCoordinate);

  if (texColor.a <= 0.0)
    discard;

  outColor = texColor * fragmentColor;
}
)SHADER";

/*
static void GLAPIENTRY GlMessageCallback(GLenum, GLenum type, GLuint, GLenum, GLsizei, const GLchar* message, const void* renderer) {
  if (type == GL_DEBUG_TYPE_ERROR) {
    Logger::error("GL ERROR: {}", message);
    __debugbreak();
  }
}
*/

extern EnumMap<BoolSettingMode> const BoolSettingModeNames{
  {BoolSettingMode::Enabled, "Enabled"},
  {BoolSettingMode::FromSetting, "FromSetting"},
  {BoolSettingMode::Disabled, "Disabled"}
};

bool settingModeValue(BoolSettingMode const& mode, bool const& setting) {
  if (mode == BoolSettingMode::FromSetting) {
    return setting;
  } else {
    return mode == BoolSettingMode::Enabled;
  }
}

OpenGlRenderer::OpenGlRenderer() {
  auto glewResult = glewInit();
  if (glewResult != GLEW_OK && glewResult != GLEW_ERROR_NO_GLX_DISPLAY)
    throw RendererException::format("Could not initialize GLEW: {}", (char*)glewGetErrorString(glewResult));

  Logger::info("OpenGL version: '{}' vendor: '{}' renderer: '{}' shader: '{}'",
      (const char*)glGetString(GL_VERSION),
      (const char*)glGetString(GL_VENDOR),
      (const char*)glGetString(GL_RENDERER),
      (const char*)glGetString(GL_SHADING_LANGUAGE_VERSION));

  glClearColor(0.0, 0.0, 0.0, 1.0);
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  glDisable(GL_DEPTH_TEST);
  if (GLEW_VERSION_4_3) {
    //glEnable(GL_DEBUG_OUTPUT);
    //glDebugMessageCallback(GlMessageCallback, this);
  }

  m_whiteTexture = createGlTexture(Image::filled({1, 1}, Vec4B(255, 255, 255, 255), PixelFormat::RGBA32),
      TextureAddressing::Clamp,
      TextureFiltering::Nearest);
  m_immediateRenderBuffer = createGlRenderBuffer();

  loadEffectConfig("internal", JsonObject(), {{"vertex", DefaultVertexShader}, {"fragment", DefaultFragmentShader}});

  m_limitTextureGroupSize = false;
  m_useMultiTexturing = true;
  m_multiSampling = false;
  m_hdrSetting = true;

  logGlErrorSummary("OpenGL errors during renderer initialization");
}

OpenGlRenderer::~OpenGlRenderer() {
  for (auto& effect : m_effects)
    glDeleteProgram(effect.second.program);

  m_frameBuffers.clear();
  logGlErrorSummary("OpenGL errors during shutdown");
}

String OpenGlRenderer::rendererId() const {
  return "OpenGL20";
}

Vec2U OpenGlRenderer::screenSize() const {
  return m_screenSize;
}

void OpenGlRenderer::parseGlTextureFormat(Maybe<String> const& explicitFormat, bool hdr, bool alpha, GLenum& internalFormat, GLenum& format, GLenum& type) {
  if (explicitFormat) {
    String f = explicitFormat->toUpper();
    if (f == "RGBA32F") {
      internalFormat = GL_RGBA32F; format = GL_RGBA; type = GL_FLOAT; return;
    } else if (f == "RGB32F") {
      internalFormat = GL_RGB32F; format = GL_RGB; type = GL_FLOAT; return;
    } else if (f == "RGBA16F") {
      internalFormat = GL_RGBA16F; format = GL_RGBA; type = GL_FLOAT; return;
    } else if (f == "RGB16F") {
      internalFormat = GL_RGB16F; format = GL_RGB; type = GL_FLOAT; return;
    } else if (f == "RG32F") {
      internalFormat = GL_RG32F; format = GL_RG; type = GL_FLOAT; return;
    } else if (f == "RG16F") {
      internalFormat = GL_RG16F; format = GL_RG; type = GL_FLOAT; return;
    } else if (f == "R32F") {
      internalFormat = GL_R32F; format = GL_RED; type = GL_FLOAT; return;
    } else if (f == "R16F") {
      internalFormat = GL_R16F; format = GL_RED; type = GL_FLOAT; return;
    } else if (f == "RGBA8") {
      internalFormat = GL_RGBA8; format = GL_RGBA; type = GL_UNSIGNED_BYTE; return;
    } else if (f == "RGB8") {
      internalFormat = GL_RGB8; format = GL_RGB; type = GL_UNSIGNED_BYTE; return;
    }
  }
  format = alpha ? GL_RGBA : GL_RGB;
  internalFormat = hdr
      ? (alpha ? GL_RGBA16F : GL_RGB16F)
      : (alpha ? GL_RGBA8 : GL_RGB8);
  type = hdr ? GL_FLOAT : GL_UNSIGNED_BYTE;
}

void OpenGlRenderer::uploadUniformValue(GLint loc, RenderEffectParameter const& value) {
  if (loc == -1)
    return;
  if (auto v = value.ptr<bool>())
    glUniform1i(loc, *v ? 1 : 0);
  else if (auto v = value.ptr<int>())
    glUniform1i(loc, *v);
  else if (auto v = value.ptr<float>())
    glUniform1f(loc, *v);
  else if (auto v = value.ptr<Vec2F>())
    glUniform2f(loc, (*v)[0], (*v)[1]);
  else if (auto v = value.ptr<Vec3F>())
    glUniform3f(loc, (*v)[0], (*v)[1], (*v)[2]);
  else if (auto v = value.ptr<Vec4F>())
    glUniform4f(loc, (*v)[0], (*v)[1], (*v)[2], (*v)[3]);
}

void OpenGlRenderer::applyBlendMode(BlendMode mode) {
  if (m_currentBlendMode == mode)
    return;
  m_currentBlendMode = mode;
  switch (mode) {
    case BlendMode::Alpha:
      glEnable(GL_BLEND);
      glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
      break;
    case BlendMode::Additive:
      glEnable(GL_BLEND);
      glBlendFunc(GL_SRC_ALPHA, GL_ONE);
      break;
    case BlendMode::AdditiveRaw:
      glEnable(GL_BLEND);
      glBlendFunc(GL_ONE, GL_ONE);
      break;
    case BlendMode::Multiply:
      glEnable(GL_BLEND);
      glBlendFunc(GL_DST_COLOR, GL_ZERO);
      break;
    case BlendMode::Replace:
      glDisable(GL_BLEND);
      break;
  }
}

OpenGlRenderer::GlFrameBuffer::GlFrameBuffer(Json const& fbConfig) : config(fbConfig) {
  clear = config.getBool("clear", true);

  String sizeModeStr = config.getString("sizeMode", "screen");
  if (sizeModeStr.equalsIgnoreCase("tileGrid"))
    sizeMode = SizeMode::TileGrid;
  else if (sizeModeStr.equalsIgnoreCase("fixed") || config.optArray("size"))
    sizeMode = SizeMode::Fixed;
  else
    sizeMode = SizeMode::Screen;

  hdrMode = BoolSettingModeNames.getLeft(config.getString("hdr", "Disabled"));
  bool hdr = settingModeValue(hdrMode, config.getBool("hdrSetting", false));
  explicitFormat = config.optString("format");
  attachmentConfigs = config.getArray("attachments", {});

  sizeDiv = max<unsigned>(1, config.getUInt("sizeDiv", 1));
  sizeMul = max<unsigned>(1, config.getUInt("sizeMul", 1));

  bool allowMsaa = config.getBool("allowMultisample", sizeMode == SizeMode::Screen && sizeDiv == 1 && !explicitFormat && attachmentConfigs.empty());
  multisample = (GLEW_VERSION_4_0 && allowMsaa) ? config.getUInt("multisample", 0) : 0;
  alpha = config.getBool("alpha", false) || multisample || (explicitFormat && explicitFormat->toUpper().beginsWith("RGBA"));

  Vec2U size = Vec2U(256, 256);
  if (auto oSize = config.optArray("size")) {
    overrideSize = jsonToVec2U(*oSize);
    size = *overrideSize;
  }
  currentSize = Vec2U(max<unsigned>(1, size[0]), max<unsigned>(1, size[1]));

  auto addressing = TextureAddressingNames.getLeft(config.getString("textureAddressing", "clamp"));
  auto filtering = TextureFilteringNames.getLeft(config.getString("textureFiltering", "nearest"));
  GLenum target = multisample ? GL_TEXTURE_2D_MULTISAMPLE : GL_TEXTURE_2D;

  auto createAttachmentTex = [&](Maybe<String> const& fmtOverride) -> RefPtr<GlLoneTexture> {
    auto tex = make_ref<GlLoneTexture>();
    tex->textureFiltering = filtering;
    tex->textureAddressing = addressing;
    tex->textureSize = currentSize;
    glGenTextures(1, &tex->textureId);
    if (tex->textureId == 0)
      throw RendererException("Could not generate OpenGL texture for framebuffer");

    glBindTexture(target, tex->glTextureId());
    GLenum internalFormat, format, type;
    parseGlTextureFormat(fmtOverride ? fmtOverride : explicitFormat, hdr, alpha, internalFormat, format, type);

    if (multisample) {
      GLenum msFormat = hdr ? GL_RGBA16F : GL_RGBA8;
      glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, multisample, msFormat, currentSize[0], currentSize[1], GL_TRUE);
    } else {
      glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, currentSize[0], currentSize[1], 0, format, type, NULL);
      if (addressing == TextureAddressing::Clamp) {
        glTexParameteri(target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
      } else {
        glTexParameteri(target, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(target, GL_TEXTURE_WRAP_T, GL_REPEAT);
      }
      if (filtering == TextureFiltering::Nearest) {
        glTexParameterf(target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameterf(target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
      } else {
        glTexParameterf(target, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameterf(target, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
      }
    }
    return tex;
  };

  texture = createAttachmentTex(attachmentConfigs.empty() ? Maybe<String>() : attachmentConfigs[0].optString("format"));

  glGenFramebuffers(1, &id);
  if (!id)
    throw RendererException("Failed to create OpenGL framebuffer");

  glBindFramebuffer(GL_FRAMEBUFFER, id);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, target, texture->glTextureId(), 0);

  if (attachmentConfigs.size() > 1) {
    List<GLenum> drawBuffers = {GL_COLOR_ATTACHMENT0};
    for (size_t i = 1; i < attachmentConfigs.size(); ++i) {
      auto extraTex = createAttachmentTex(attachmentConfigs[i].optString("format"));
      glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + (GLenum)i, target, extraTex->glTextureId(), 0);
      extraAttachments.append(extraTex);
      drawBuffers.append(GL_COLOR_ATTACHMENT0 + (GLenum)i);
    }
    glDrawBuffers((GLsizei)drawBuffers.size(), drawBuffers.ptr());
  }

  auto framebufferStatus = glCheckFramebufferStatus(GL_FRAMEBUFFER);
  if (framebufferStatus != GL_FRAMEBUFFER_COMPLETE)
    throw RendererException("OpenGL framebuffer is not complete!");

  glClear(GL_COLOR_BUFFER_BIT);
}

void OpenGlRenderer::GlFrameBuffer::makeAlt(Vec2U const& refSize) {
  bool hdr = settingModeValue(hdrMode, config.getBool("hdrSetting", false));
  Vec2U size = currentSize;
  if (sizeMode == SizeMode::Fixed && overrideSize)
    size = *overrideSize;
  else if (sizeMode == SizeMode::Screen && refSize[0] > 0 && refSize[1] > 0)
    size = Vec2U(max<unsigned>(1, refSize[0] / sizeDiv), max<unsigned>(1, refSize[1] / sizeDiv));
  currentSize = Vec2U(max<unsigned>(1, size[0]), max<unsigned>(1, size[1]));

  auto addressing = TextureAddressingNames.getLeft(config.getString("textureAddressing", "clamp"));
  auto filtering = TextureFilteringNames.getLeft(config.getString("textureFiltering", "nearest"));
  GLenum target = multisample ? GL_TEXTURE_2D_MULTISAMPLE : GL_TEXTURE_2D;

  auto createAttachmentTex = [&](Maybe<String> const& fmtOverride) -> RefPtr<GlLoneTexture> {
    auto tex = make_ref<GlLoneTexture>();
    tex->textureFiltering = filtering;
    tex->textureAddressing = addressing;
    tex->textureSize = currentSize;
    glGenTextures(1, &tex->textureId);
    if (tex->textureId == 0)
      throw RendererException("Could not generate OpenGL texture for framebuffer");

    glBindTexture(target, tex->glTextureId());
    GLenum internalFormat, format, type;
    parseGlTextureFormat(fmtOverride ? fmtOverride : explicitFormat, hdr, alpha, internalFormat, format, type);

    if (multisample) {
      GLenum msFormat = hdr ? GL_RGBA16F : GL_RGBA8;
      glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, multisample, msFormat, currentSize[0], currentSize[1], GL_TRUE);
    } else {
      glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, currentSize[0], currentSize[1], 0, format, type, NULL);
      if (addressing == TextureAddressing::Clamp) {
        glTexParameteri(target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
      } else {
        glTexParameteri(target, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(target, GL_TEXTURE_WRAP_T, GL_REPEAT);
      }
      if (filtering == TextureFiltering::Nearest) {
        glTexParameterf(target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameterf(target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
      } else {
        glTexParameterf(target, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameterf(target, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
      }
    }
    return tex;
  };

  altTexture = createAttachmentTex(attachmentConfigs.empty() ? Maybe<String>() : attachmentConfigs[0].optString("format"));

  altId = 0;
  glGenFramebuffers(1, &altId);
  if (!altId)
    throw RendererException("Failed to create OpenGL framebuffer");

  glBindFramebuffer(GL_FRAMEBUFFER, altId);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, target, altTexture->glTextureId(), 0);

  if (attachmentConfigs.size() > 1) {
    List<GLenum> drawBuffers = {GL_COLOR_ATTACHMENT0};
    for (size_t i = 1; i < attachmentConfigs.size(); ++i) {
      auto extraTex = createAttachmentTex(attachmentConfigs[i].optString("format"));
      glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + (GLenum)i, target, extraTex->glTextureId(), 0);
      altExtraAttachments.append(extraTex);
      drawBuffers.append(GL_COLOR_ATTACHMENT0 + (GLenum)i);
    }
    glDrawBuffers((GLsizei)drawBuffers.size(), drawBuffers.ptr());
  }

  auto framebufferStatus = glCheckFramebufferStatus(GL_FRAMEBUFFER);
  if (framebufferStatus != GL_FRAMEBUFFER_COMPLETE)
    throw RendererException("OpenGL framebuffer is not complete!");

  glClear(GL_COLOR_BUFFER_BIT);
  hasAlt = true;
}

void OpenGlRenderer::GlFrameBuffer::resize(Vec2U const& newSize, bool hdrSetting) {
  Vec2U clamped(max<unsigned>(1, newSize[0]), max<unsigned>(1, newSize[1]));
  if (clamped == currentSize && texture && texture->textureSize == clamped)
    return;

  currentSize = clamped;
  bool hdr = settingModeValue(hdrMode, hdrSetting);

  auto resizeTex = [&](RefPtr<GlLoneTexture>& tex, Maybe<String> const& fmtOverride, bool isMsaa) {
    if (!tex)
      return;
    tex->textureSize = currentSize;
    GLenum internalFormat, format, type;
    parseGlTextureFormat(fmtOverride ? fmtOverride : explicitFormat, hdr, alpha, internalFormat, format, type);
    if (isMsaa) {
      GLenum msFormat = hdr ? GL_RGBA16F : GL_RGBA8;
      glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, tex->glTextureId());
      glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, multisample, msFormat, currentSize[0], currentSize[1], GL_TRUE);
    } else {
      glBindTexture(GL_TEXTURE_2D, tex->glTextureId());
      glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, currentSize[0], currentSize[1], 0, format, type, NULL);
    }
  };

  Maybe<String> firstFmt = attachmentConfigs.empty() ? Maybe<String>() : attachmentConfigs[0].optString("format");
  resizeTex(texture, firstFmt, multisample > 0);
  for (size_t i = 0; i < extraAttachments.size(); ++i)
    resizeTex(extraAttachments[i], attachmentConfigs[i + 1].optString("format"), multisample > 0);

  if (hasAlt) {
    resizeTex(altTexture, firstFmt, multisample > 0);
    for (size_t i = 0; i < altExtraAttachments.size(); ++i)
      resizeTex(altExtraAttachments[i], attachmentConfigs[i + 1].optString("format"), multisample > 0);
  }

  if (resolveTexture)
    resizeTex(resolveTexture, firstFmt, false);

  // Clear newly allocated storage so clear=false temporal FBOs start clean
  GLint prevDrawFb = 0;
  glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prevDrawFb);
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, id);
  glClear(GL_COLOR_BUFFER_BIT);
  if (hasAlt) {
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, altId);
    glClear(GL_COLOR_BUFFER_BIT);
  }
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, prevDrawFb);
  resolveDirty = true;
}

auto OpenGlRenderer::GlFrameBuffer::resolveForSampling(bool useAlt, unsigned attachmentIndex) -> RefPtr<GlLoneTexture> {
  if (!multisample) {
    if (attachmentIndex == 0)
      return (useAlt && hasAlt) ? altTexture : texture;
    auto& extras = (useAlt && hasAlt) ? altExtraAttachments : extraAttachments;
    if (attachmentIndex - 1 < extras.size())
      return extras[attachmentIndex - 1];
    return (useAlt && hasAlt) ? altTexture : texture;
  }

  // Automatic MSAA resolve into a standard GL_TEXTURE_2D so sampler2D effects work seamlessly with AA enabled
  if (!resolveId || !resolveTexture) {
    bool hdr = settingModeValue(hdrMode, config.getBool("hdrSetting", false));
    auto addressing = TextureAddressingNames.getLeft(config.getString("textureAddressing", "clamp"));
    auto filtering = TextureFilteringNames.getLeft(config.getString("textureFiltering", "linear"));

    resolveTexture = make_ref<GlLoneTexture>();
    resolveTexture->textureFiltering = filtering;
    resolveTexture->textureAddressing = addressing;
    resolveTexture->textureSize = currentSize;
    glGenTextures(1, &resolveTexture->textureId);
    glBindTexture(GL_TEXTURE_2D, resolveTexture->textureId);

    GLenum internalFormat, format, type;
    parseGlTextureFormat(explicitFormat, hdr, true, internalFormat, format, type);
    glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, currentSize[0], currentSize[1], 0, format, type, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, addressing == TextureAddressing::Clamp ? GL_CLAMP_TO_EDGE : GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, addressing == TextureAddressing::Clamp ? GL_CLAMP_TO_EDGE : GL_REPEAT);
    glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filtering == TextureFiltering::Nearest ? GL_NEAREST : GL_LINEAR);
    glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filtering == TextureFiltering::Nearest ? GL_NEAREST : GL_LINEAR);

    glGenFramebuffers(1, &resolveId);
    GLint prevFb = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFb);
    glBindFramebuffer(GL_FRAMEBUFFER, resolveId);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, resolveTexture->textureId, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, prevFb);
  }

  GLint prevReadFb = 0, prevDrawFb = 0;
  glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prevReadFb);
  glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prevDrawFb);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, (useAlt && hasAlt) ? altId : id);
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolveId);
  glBlitFramebuffer(0, 0, currentSize[0], currentSize[1], 0, 0, currentSize[0], currentSize[1], GL_COLOR_BUFFER_BIT, GL_NEAREST);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, prevReadFb);
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, prevDrawFb);
  resolveDirty = false;
  return resolveTexture;
}

void OpenGlRenderer::GlFrameBuffer::swap() {
  if (!hasAlt)
    throw RendererException("Attempting to swap framebuffer without an alt!");
  
  std::swap(id, altId);
  std::swap(texture, altTexture);
  std::swap(extraAttachments, altExtraAttachments);
  justSwapped = true;
}

OpenGlRenderer::GlFrameBuffer::~GlFrameBuffer() {
  if (id)
    glDeleteFramebuffers(1, &id);
  if (altId)
    glDeleteFramebuffers(1, &altId);
  if (resolveId)
    glDeleteFramebuffers(1, &resolveId);
  texture.reset();
  altTexture.reset();
  resolveTexture.reset();
  extraAttachments.clear();
  altExtraAttachments.clear();
}

void OpenGlRenderer::loadConfig(Json const& config) {
  m_currentFrameBuffer.reset();
  m_frameBuffers.clear();

  // Effects will keep any framebuffer textures they use
  // alive indefinitely, so clear them out here as well
  for (auto& effect : m_effects) {
    for (auto& texture : effect.second.textures) {
      texture.second.textureValue.reset();
    }
  }

  for (auto& pair : config.getObject("frameBuffers", {})) {
    Json fbCfg = pair.second;
    fbCfg = fbCfg.set("multisample", m_multiSampling);
    fbCfg = fbCfg.set("hdrSetting", m_hdrSetting);
    Logger::info("Creating framebuffer {}", pair.first);
    auto buf = make_ref<GlFrameBuffer>(fbCfg);
    if (fbCfg.getBool("double", false)) {
      buf->makeAlt(m_screenSize);
    }
    m_frameBuffers[pair.first] = buf;
  }

  for (auto& pair : config.getObject("textures", {})) {
    Json texCfg = pair.second;
    Logger::info("Creating texture {}", pair.first);
    
    auto textureAddressing = TextureAddressingNames.getLeft(texCfg.getString("textureAddressing", "clamp"));
    auto textureFiltering = TextureFilteringNames.getLeft(texCfg.getString("textureFiltering", "nearest"));
    auto initialSize = Vec2U(0, 0);
    if (auto iSize = texCfg.optArray("initialSize"))
      initialSize = jsonToVec2U(*iSize);
    
    auto tex = createGlTexture(textureAddressing, textureFiltering, initialSize);
    m_textures[pair.first] = tex;
  }

  for (auto& effect : m_effects) {
    auto fbts = effect.second.config.optArray("frameBufferTextures");
    for (auto& texture : effect.second.textures) {
      // a framebuffer texture listed for the effect takes the slot instead
      bool fbTexture = false;
      if (fbts) {
        for (auto const& fbt : *fbts)
          fbTexture |= fbt.optString("texture") == texture.first;
      }
      if (!fbTexture) {
        if (auto tex = m_textures.ptr(texture.first))
          texture.second.textureValue = *tex;
      }
    }
  }

  setScreenSize(m_screenSize);
  setTileGridSize(m_tileGridSize);
  m_config = config;
}

void OpenGlRenderer::loadEffectConfig(String const& name, Json const& effectConfig, StringMap<String> const& shaders) {
  if (auto effect = m_effects.ptr(name)) {
    Logger::info("Reloading OpenGL effect {}", name);
    glDeleteProgram(effect->program);
    m_effects.erase(name);
    if (m_currentEffect && m_currentEffect->name == name)
      m_currentEffect = nullptr;
  }

  GLint status = 0;
  char logBuffer[4096];

  auto compileShaderSource = [&](GLenum type, String const& stageName, char const* sourcePtr) -> GLuint {
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &sourcePtr, NULL);
    glCompileShader(shader);

    glGetShaderiv(shader, GL_COMPILE_STATUS, &status);
    if (!status) {
      glGetShaderInfoLog(shader, sizeof(logBuffer), NULL, logBuffer);
      glDeleteShader(shader);
      throw RendererException(strf("Failed to compile {} shader for effect '{}': {}\n", stageName, name, logBuffer));
    }

    return shader;
  };

  auto compileShader = [&](GLenum type, String const& stageName) -> GLuint {
    auto* source = shaders.ptr(stageName);
    if (!source)
      return 0;
    return compileShaderSource(type, stageName, source->utf8Ptr());
  };

  GLuint vertexShader = 0, fragmentShader = 0;
  try {
    vertexShader = compileShader(GL_VERTEX_SHADER, "vertex");
    fragmentShader = compileShader(GL_FRAGMENT_SHADER, "fragment");
  }
  catch (RendererException const& e) {
    Logger::error("Shader compile error, using default: {}", e.what());
    if (vertexShader) glDeleteShader(vertexShader);
    if (fragmentShader) glDeleteShader(fragmentShader);
    vertexShader = compileShaderSource(GL_VERTEX_SHADER, "default_vertex", DefaultVertexShader);
    fragmentShader = compileShaderSource(GL_FRAGMENT_SHADER, "default_fragment", DefaultFragmentShader);
  }

  GLuint program = glCreateProgram();

  if (vertexShader)
    glAttachShader(program, vertexShader);
  if (fragmentShader)
    glAttachShader(program, fragmentShader);
  // Bind standard MRT fragment output names so GLSL 140 effects can use multiple attachments seamlessly
  glBindFragDataLocation(program, 0, "outColor");
  glBindFragDataLocation(program, 1, "outColor1");
  glBindFragDataLocation(program, 2, "outColor2");
  glBindFragDataLocation(program, 3, "outColor3");
  glLinkProgram(program);

  if (vertexShader)
    glDeleteShader(vertexShader);
  if (fragmentShader)
    glDeleteShader(fragmentShader);

  glGetProgramiv(program, GL_LINK_STATUS, &status);
  if (!status) {
    glGetProgramInfoLog(program, sizeof(logBuffer), NULL, logBuffer);
    glDeleteProgram(program);
    throw RendererException(strf("Failed to link program '{}': {}\n", name, logBuffer));
  }

  glUseProgram(m_program = program);

  auto& effect = m_effects.emplace(name, Effect()).first->second;
  effect.name = name;
  effect.program = m_program;
  effect.config = effectConfig;
  effect.includeVBTextures = effectConfig.getBool("includeVBTextures", true);
  effect.blendMode = BlendModeNames.getLeft(effectConfig.getString("blendMode", "alpha"));
  m_currentEffect = &effect;
  setupGlUniforms(effect, m_screenSize);

  for (auto const& p : effectConfig.getObject("effectParameters", {})) {
    EffectParameter effectParameter;

    effectParameter.parameterUniform = glGetUniformLocation(m_program, p.second.getString("uniform").utf8Ptr());
    if (effectParameter.parameterUniform == -1) {
      Logger::warn("OpenGL20 effect parameter '{}' in effect '{}' has no associated uniform, skipping", p.first, name);
    } else {
      String type = p.second.getString("type");
      if (type == "bool") {
        effectParameter.parameterType = RenderEffectParameter::typeIndexOf<bool>();
      } else if (type == "int") {
        effectParameter.parameterType = RenderEffectParameter::typeIndexOf<int>();
      } else if (type == "float") {
        effectParameter.parameterType = RenderEffectParameter::typeIndexOf<float>();
      } else if (type == "vec2") {
        effectParameter.parameterType = RenderEffectParameter::typeIndexOf<Vec2F>();
      } else if (type == "vec3") {
        effectParameter.parameterType = RenderEffectParameter::typeIndexOf<Vec3F>();
      } else if (type == "vec4") {
        effectParameter.parameterType = RenderEffectParameter::typeIndexOf<Vec4F>();
      } else {
        throw RendererException::format("Unrecognized effect parameter type '{}'", type);
      }

      if (p.second.getBool("scriptable",false)) {
        if (Json def = p.second.get("default", {})) {
          if (type == "bool") {
            effectParameter.parameterValue = (RenderEffectParameter)def.toBool();
          } else if (type == "int") {
            effectParameter.parameterValue = (RenderEffectParameter)(int)def.toInt();
          } else if (type == "float") {
            effectParameter.parameterValue = (RenderEffectParameter)def.toFloat();
          } else if (type == "vec2") {
            effectParameter.parameterValue = (RenderEffectParameter)jsonToVec2F(def);
          } else if (type == "vec3") {
            effectParameter.parameterValue = (RenderEffectParameter)jsonToVec3F(def);
          } else if (type == "vec4") {
            effectParameter.parameterValue = (RenderEffectParameter)jsonToVec4F(def);
          }
        }
        effect.scriptables[p.first] = effectParameter;
      } else {
        effect.parameters[p.first] = effectParameter;
        if (Json def = p.second.get("default", {})) {
          if (type == "bool") {
            setEffectParameter(p.first, def.toBool());
          } else if (type == "int") {
            setEffectParameter(p.first, (int)def.toInt());
          } else if (type == "float") {
            setEffectParameter(p.first, def.toFloat());
          } else if (type == "vec2") {
            setEffectParameter(p.first, jsonToVec2F(def));
          } else if (type == "vec3") {
            setEffectParameter(p.first, jsonToVec3F(def));
          } else if (type == "vec4") {
            setEffectParameter(p.first, jsonToVec4F(def));
          }
        }
      }
    }
  }

  // Assign each texture parameter a texture unit starting with MultiTextureCount, the first
  // few texture units are used by the primary textures being drawn.  Currently,
  // maximum texture units are not checked.
  unsigned parameterTextureUnit = effect.includeVBTextures ? MultiTextureCount : 0;

  for (auto const& p : effectConfig.getObject("effectTextures", {})) {
    EffectTexture effectTexture;
    effectTexture.textureUniform = glGetUniformLocation(m_program, p.second.getString("textureUniform").utf8Ptr());
    if (effectTexture.textureUniform == -1) {
      Logger::warn("OpenGL20 effect parameter '{}' has no associated uniform, skipping", p.first);
    } else {
        effectTexture.textureUnit = parameterTextureUnit++;
        glUniform1i(effectTexture.textureUniform, effectTexture.textureUnit);
        
        if (m_textures.contains(p.first)) {
          // in cases where the texture may share a name with a texture while also being defined as a texture for a framebuffer, the framebuffer will override it anyway.
          effectTexture.textureValue = m_textures.get(p.first);
        }
        
        if (auto tsu = p.second.optString("textureSizeUniform")) {
          effectTexture.textureSizeUniform = glGetUniformLocation(m_program, tsu->utf8Ptr());
          if (effectTexture.textureSizeUniform == -1)
            Logger::warn("OpenGL20 effect parameter '{}' has textureSizeUniform '{}' with no associated uniform", p.first, *tsu);
        }

      effect.textures[p.first] = effectTexture;
    }
  }
  
  if (auto outFrameBufferId = effect.config.optString("frameBuffer")) {
    if (auto blitFrameBufferId = effect.config.optString("blitFrameBuffer")) {
      if ((*outFrameBufferId).equals((*blitFrameBufferId))) {
        effect.doubleBuffered = true;
      }
    }
    if (!effect.doubleBuffered) {
      if (auto fbts = effect.config.optArray("frameBufferTextures")) {
        for (auto const& fbt : *fbts) {
          if (auto inFrameBufferId = fbt.optString("framebuffer")) {
            if ((*outFrameBufferId).equals((*inFrameBufferId))) {
              effect.doubleBuffered = true;
              break;
            }
          }
        }
      }
    }
  }

  if (DebugEnabled)
    logGlErrorSummary("OpenGL errors setting effect config");
}

void OpenGlRenderer::setEffectParameter(String const& parameterName, RenderEffectParameter const& value) {
  if (!m_currentEffect)
    return;
  auto ptr = m_currentEffect->parameters.ptr(parameterName);
  if (!ptr || (ptr->parameterValue && *ptr->parameterValue == value))
    return;

  if (ptr->parameterType != value.typeIndex())
    throw RendererException::format("OpenGlRenderer::setEffectParameter '{}' parameter type mismatch", parameterName);

  flushImmediatePrimitives();

  uploadUniformValue(ptr->parameterUniform, value);
  ptr->parameterValue = value;
}

void OpenGlRenderer::setEffectScriptableParameter(String const& effectName, String const& parameterName, RenderEffectParameter const& value) {
  auto find = m_effects.find(effectName);
  if (find == m_effects.end())
    return;

  Effect& effect = find->second;
  
  auto ptr = effect.scriptables.ptr(parameterName);
  if (!ptr || (ptr->parameterValue && *ptr->parameterValue == value))
    return;

  if (ptr->parameterType != value.typeIndex())
    throw RendererException::format("OpenGlRenderer::setEffectScriptableParameter '{}' parameter type mismatch", parameterName);

  ptr->parameterValue = value;
  if (m_currentEffect == &effect) {
    flushImmediatePrimitives();
    uploadUniformValue(ptr->parameterUniform, value);
  }
}

Maybe<RenderEffectParameter> OpenGlRenderer::getEffectScriptableParameter(String const& effectName, String const& parameterName) {
  auto find = m_effects.find(effectName);
  if (find == m_effects.end())
    return {};

  Effect& effect = find->second;

  auto ptr = effect.scriptables.ptr(parameterName);
  if (!ptr)
    return {};
  
  return ptr->parameterValue;
}
Maybe<VariantTypeIndex> OpenGlRenderer::getEffectScriptableParameterType(String const& effectName, String const& parameterName) {
  auto find = m_effects.find(effectName);
  if (find == m_effects.end())
    return {};

  Effect& effect = find->second;

  auto ptr = effect.scriptables.ptr(parameterName);
  if (!ptr)
    return {};
  
  return ptr->parameterType;
}

void OpenGlRenderer::setGlobalEffectParameter(String const& parameterName, RenderEffectParameter const& value) {
  auto existing = m_globalParameters.ptr(parameterName);
  if (existing && *existing == value)
    return;

  m_globalParameters[parameterName] = value;

  if (m_currentEffect) {
    GLint loc = m_currentEffect->getUniform(parameterName);
    if (loc != -1) {
      flushImmediatePrimitives();
      uploadUniformValue(loc, value);
    }
  }
}

Maybe<RenderEffectParameter> OpenGlRenderer::getGlobalEffectParameter(String const& parameterName) const {
  if (auto ptr = m_globalParameters.ptr(parameterName))
    return *ptr;
  return {};
}

void OpenGlRenderer::setTexture(String const& textureName, ImageView const& image) {
  RefPtr<GlLoneTexture> ptr;
  if (auto existing = m_textures.ptr(textureName)) {
    ptr = *existing;
  } else {
    ptr = createGlTexture(TextureAddressing::Clamp, TextureFiltering::Nearest, image.size);
    m_textures[textureName] = ptr;
    for (auto& effect : m_effects) {
      if (auto ePtr = effect.second.textures.ptr(textureName)) {
        if (!ePtr->textureValue)
          ePtr->textureValue = ptr;
      }
    }
  }

  flushImmediatePrimitives();

  if (ptr->textureId == 0) {
    Logger::warn("Attempting to set image for improperly initialized texture {}.", textureName);
    return;
  } else {
    glBindTexture(GL_TEXTURE_2D, ptr->textureId);
    ptr->textureSize = image.size;
    uploadTextureImage(image.format, image.size, image.data);
  }

  if (m_currentEffect && m_currentEffect->textures.contains(textureName)) {
    auto ePtr = m_currentEffect->textures.ptr(textureName);
    if (ePtr->textureSizeUniform != -1) {
      auto textureSize = ptr->glTextureSize();
      glUniform2f(ePtr->textureSizeUniform, textureSize[0], textureSize[1]);
    }
  }
}

void OpenGlRenderer::setTileGridSize(Vec2U tileGridSize) {
  Vec2U clamped(max<unsigned>(1, tileGridSize[0]), max<unsigned>(1, tileGridSize[1]));
  m_tileGridSize = clamped;
  for (auto& frameBuffer : m_frameBuffers) {
    if (frameBuffer.second->sizeMode == GlFrameBuffer::SizeMode::TileGrid) {
      unsigned mul = frameBuffer.second->sizeMul;
      frameBuffer.second->resize(Vec2U(clamped[0] * mul, clamped[1] * mul), m_hdrSetting);
    }
  }
}

Vec2U OpenGlRenderer::currentFrameBufferSize() const {
  return m_currentFrameBuffer ? m_currentFrameBuffer->currentSize : m_screenSize;
}

String OpenGlRenderer::currentEffectName() const {
  return m_currentEffect ? m_currentEffect->name : String();
}

bool OpenGlRenderer::switchEffectConfig(String const& name) {
  flushImmediatePrimitives();
  auto find = m_effects.find(name);
  if (find == m_effects.end())
    return false;

  Effect& effect = find->second;
  if (m_currentEffect == &effect && !effect.doubleBuffered)
    return true;

  auto effectScreenSize = m_screenSize;
  
  auto outFrameBufferId = effect.config.optString("frameBuffer");
  if (outFrameBufferId) {
    auto buf = getGlFrameBuffer(*outFrameBufferId);
    effectScreenSize = buf->currentSize;
    if (effect.doubleBuffered) {
      if (!buf->hasAlt) {
        Logger::warn("Effect {} should be double buffered, but framebuffer {} doesn't have an alt! Making one!", name, *outFrameBufferId);
        buf->makeAlt(m_screenSize);
      }
      buf->swap();
    }
    switchGlFrameBuffer(buf);
    buf->resolveDirty = true;
  } else {
    m_currentFrameBuffer.reset();
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
  }

  m_currentViewportSize = effectScreenSize;
  glViewport(0, 0, effectScreenSize[0], effectScreenSize[1]);
  applyBlendMode(effect.blendMode);

  glUseProgram(m_program = effect.program);
  setupGlUniforms(effect, effectScreenSize);
  m_currentEffect = &effect;

  setEffectParameter("vertexRounding", m_multiSampling > 0);
  if (auto fbts = effect.config.optArray("frameBufferTextures")) {
    for (auto const& fbt : *fbts) {
      if (auto frameBufferId = fbt.optString("framebuffer")) {
        auto textureUniform = fbt.getString("texture");
        auto ptr = m_currentEffect->textures.ptr(textureUniform);
        if (ptr) {
          bool swapped = effect.doubleBuffered && outFrameBufferId && (*frameBufferId).equals(*outFrameBufferId);
          unsigned attachmentIdx = fbt.getUInt("attachment", 0);
          auto buf = getGlFrameBuffer(*frameBufferId);
          auto texture = buf->resolveForSampling(swapped, attachmentIdx);
          ptr->textureValue = texture;
          if (ptr->textureSizeUniform != -1 && ptr->textureValue) {
            auto textureSize = ptr->textureValue->glTextureSize();
            glUniform2f(ptr->textureSizeUniform, textureSize[0], textureSize[1]);
          }
        }
      }
    }
  }
  
  if (auto blitFrameBufferId = effect.config.optString("blitFrameBuffer"))
    blitGlFrameBuffer(getGlFrameBuffer(*blitFrameBufferId), effect.doubleBuffered);
  
  return true;
}

void OpenGlRenderer::setScissorRect(Maybe<RectI> const& scissorRect) {
  if (scissorRect == m_scissorRect)
    return;

  flushImmediatePrimitives();

  m_scissorRect = scissorRect;
  if (m_scissorRect) {
    glEnable(GL_SCISSOR_TEST);
    glScissor(m_scissorRect->xMin(), m_scissorRect->yMin(), m_scissorRect->width(), m_scissorRect->height());
  } else {
    glDisable(GL_SCISSOR_TEST);
  }
}

TexturePtr OpenGlRenderer::createTexture(Image const& texture, TextureAddressing addressing, TextureFiltering filtering) {
  return createGlTexture(texture, addressing, filtering);
}

void OpenGlRenderer::setSizeLimitEnabled(bool enabled) {
  m_limitTextureGroupSize = enabled;
}

void OpenGlRenderer::setMultiTexturingEnabled(bool enabled) {
  m_useMultiTexturing = enabled;
}

void OpenGlRenderer::setMultiSampling(unsigned multiSampling) {
  if (m_multiSampling == multiSampling)
    return;

  m_multiSampling = multiSampling;
  if (m_multiSampling) {
    glEnable(GL_MULTISAMPLE);
    glEnable(GL_SAMPLE_SHADING);
    glMinSampleShading(1.f);
  } else {
    glMinSampleShading(0.f);
    glDisable(GL_SAMPLE_SHADING);
    glDisable(GL_MULTISAMPLE);
  }
  loadConfig(m_config);
}

void OpenGlRenderer::setMainHDR(bool enabled) {
  if (m_hdrSetting == enabled)
    return;
  
  m_hdrSetting = enabled;
  loadConfig(m_config);
}

TextureGroupPtr OpenGlRenderer::createTextureGroup(TextureGroupSize textureSize, TextureFiltering filtering) {
  int maxTextureSize;
  glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);
  maxTextureSize = min(maxTextureSize, (2 << 14));
  // Large texture sizes are not always supported
  if (textureSize == TextureGroupSize::Large && (m_limitTextureGroupSize || maxTextureSize < 4096))
    textureSize = TextureGroupSize::Medium;

  unsigned atlasNumCells;
  if (textureSize == TextureGroupSize::Large)
    atlasNumCells = 256;
  else if (textureSize == TextureGroupSize::Medium)
    atlasNumCells = 128;
  else // TextureGroupSize::Small
    atlasNumCells = 64;

  Logger::info("detected supported OpenGL texture size {}, using atlasNumCells {}", maxTextureSize, atlasNumCells);

  auto glTextureGroup = make_shared<GlTextureGroup>(atlasNumCells);
  glTextureGroup->textureAtlasSet.textureFiltering = filtering;
  m_liveTextureGroups.append(glTextureGroup);
  return glTextureGroup;
}

RenderBufferPtr OpenGlRenderer::createRenderBuffer() {
  return createGlRenderBuffer();
}

List<RenderPrimitive>& OpenGlRenderer::immediatePrimitives() {
  return m_immediatePrimitives;
}

void OpenGlRenderer::render(RenderPrimitive primitive) {
  m_immediatePrimitives.append(std::move(primitive));
}

void OpenGlRenderer::renderBuffer(RenderBufferPtr const& renderBuffer, Mat3F const& transformation) {
  flushImmediatePrimitives();
  renderGlBuffer(*convert<GlRenderBuffer>(renderBuffer.get()), transformation);
}

void OpenGlRenderer::flush(Mat3F const& transformation) {
  flushImmediatePrimitives(transformation);
}

void OpenGlRenderer::setScreenSize(Vec2U screenSize) {
  if (screenSize[0] == 0 || screenSize[1] == 0)
    return;
  m_screenSize = screenSize;

  for (auto& frameBuffer : m_frameBuffers) {
    if (frameBuffer.second->sizeMode != GlFrameBuffer::SizeMode::Screen)
      continue;
    unsigned sizeDiv = frameBuffer.second->sizeDiv;
    Vec2U targetSize(max<unsigned>(1, m_screenSize[0] / sizeDiv), max<unsigned>(1, m_screenSize[1] / sizeDiv));
    frameBuffer.second->resize(targetSize, m_hdrSetting);
  }

  Vec2U activeSize = currentFrameBufferSize();
  m_currentViewportSize = activeSize;
  glViewport(0, 0, activeSize[0], activeSize[1]);
  if (m_screenSizeUniform != -1)
    glUniform2f(m_screenSizeUniform, activeSize[0], activeSize[1]);
}

void OpenGlRenderer::startFrame() {
  if (m_scissorRect)
    glDisable(GL_SCISSOR_TEST);
  
  for (auto& frameBuffer : m_frameBuffers) {
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, frameBuffer.second->id);
    if (frameBuffer.second->clear)
      glClear(GL_COLOR_BUFFER_BIT);
    
    if (frameBuffer.second->hasAlt) {
      glBindFramebuffer(GL_DRAW_FRAMEBUFFER, frameBuffer.second->altId);
      if (frameBuffer.second->clear)
        glClear(GL_COLOR_BUFFER_BIT);
    }
    
    frameBuffer.second->blitted = false;
  }

  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  m_currentFrameBuffer.reset();

  glClear(GL_COLOR_BUFFER_BIT);

  if (m_scissorRect)
    glEnable(GL_SCISSOR_TEST);
}

void OpenGlRenderer::finishFrame() {
  flushImmediatePrimitives();
  // Make sure that the immediate render buffer doesn't needlessly lock texutres
  // from being compressed.
  List<RenderPrimitive> empty;
  m_immediateRenderBuffer->set(empty);

  filter(m_liveTextureGroups, [](auto const& p) {
        unsigned const CompressionsPerFrame = 1;

        if (!p.unique() || p->textureAtlasSet.totalTextures() > 0) {
          p->textureAtlasSet.compressionPass(CompressionsPerFrame);
          return true;
        }

        return false;
      });

  // Blit if another shader hasn't
  glBindFramebuffer(GL_FRAMEBUFFER, 0);

  if (DebugEnabled)
    logGlErrorSummary("OpenGL errors this frame");
}

OpenGlRenderer::GlTextureAtlasSet::GlTextureAtlasSet(unsigned atlasNumCells)
  : TextureAtlasSet(16, atlasNumCells) {}

GLuint OpenGlRenderer::GlTextureAtlasSet::createAtlasTexture(Vec2U const& size, PixelFormat pixelFormat) {
  GLuint glTextureId;
  glGenTextures(1, &glTextureId);
  if (glTextureId == 0)
    throw RendererException("Could not generate texture in OpenGlRenderer::TextureGroup::createAtlasTexture()");

  glBindTexture(GL_TEXTURE_2D, glTextureId);

  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

  if (textureFiltering == TextureFiltering::Nearest) {
    glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  } else {
    glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  }

  uploadTextureImage(pixelFormat, size, nullptr);
  return glTextureId;
}

void OpenGlRenderer::GlTextureAtlasSet::destroyAtlasTexture(GLuint const& glTexture) {
  glDeleteTextures(1, &glTexture);
}

void OpenGlRenderer::GlTextureAtlasSet::copyAtlasPixels(
    GLuint const& glTexture, Vec2U const& bottomLeft, Image const& image) {
  glBindTexture(GL_TEXTURE_2D, glTexture);

  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  GLenum format;
  auto pixelFormat = image.pixelFormat();
  if (pixelFormat == PixelFormat::RGB24)
    format = GL_RGB;
  else if (pixelFormat == PixelFormat::RGBA32)
    format = GL_RGBA;
  else if (pixelFormat == PixelFormat::BGR24)
    format = GL_BGR;
  else if (pixelFormat == PixelFormat::BGRA32)
    format = GL_BGRA;
  else
    throw RendererException("Unsupported texture format in OpenGlRenderer::TextureGroup::copyAtlasPixels");

  glTexSubImage2D(GL_TEXTURE_2D, 0, bottomLeft[0], bottomLeft[1], image.width(), image.height(), format, GL_UNSIGNED_BYTE, image.data());
}

OpenGlRenderer::GlTextureGroup::GlTextureGroup(unsigned atlasNumCells)
  : textureAtlasSet(atlasNumCells) {}

OpenGlRenderer::GlTextureGroup::~GlTextureGroup() {
  textureAtlasSet.reset();
}

TextureFiltering OpenGlRenderer::GlTextureGroup::filtering() const {
  return textureAtlasSet.textureFiltering;
}

TexturePtr OpenGlRenderer::GlTextureGroup::create(Image const& texture) {
  // If the image is empty, or would not fit in the texture atlas with border
  // pixels, just create a regular texture
  Vec2U atlasTextureSize = textureAtlasSet.atlasTextureSize();
  if (texture.empty() || texture.width() + 2 > atlasTextureSize[0] || texture.height() + 2 > atlasTextureSize[1])
    return createGlTexture(texture, TextureAddressing::Clamp, textureAtlasSet.textureFiltering);

  auto glGroupedTexture = make_ref<GlGroupedTexture>();
  glGroupedTexture->parentGroup = shared_from_this();
  glGroupedTexture->parentAtlasTexture = textureAtlasSet.addTexture(texture);

  return glGroupedTexture;
}

OpenGlRenderer::GlGroupedTexture::~GlGroupedTexture() {
  if (parentAtlasTexture)
    parentGroup->textureAtlasSet.freeTexture(parentAtlasTexture);
}

Vec2U OpenGlRenderer::GlGroupedTexture::size() const {
  return parentAtlasTexture->imageSize();
}

TextureFiltering OpenGlRenderer::GlGroupedTexture::filtering() const {
  return parentGroup->filtering();
}

TextureAddressing OpenGlRenderer::GlGroupedTexture::addressing() const {
  return TextureAddressing::Clamp;
}

GLuint OpenGlRenderer::GlGroupedTexture::glTextureId() const {
  return parentAtlasTexture->atlasTexture();
}

Vec2U OpenGlRenderer::GlGroupedTexture::glTextureSize() const {
  return parentGroup->textureAtlasSet.atlasTextureSize();
}

Vec2U OpenGlRenderer::GlGroupedTexture::glTextureCoordinateOffset() const {
  return parentAtlasTexture->atlasTextureCoordinates().min();
}

void OpenGlRenderer::GlGroupedTexture::incrementBufferUseCount() {
  if (bufferUseCount == 0)
    parentAtlasTexture->setLocked(true);
  ++bufferUseCount;
}

void OpenGlRenderer::GlGroupedTexture::decrementBufferUseCount() {
  starAssert(bufferUseCount != 0);
  if (bufferUseCount == 1)
    parentAtlasTexture->setLocked(false);
  --bufferUseCount;
}

OpenGlRenderer::GlLoneTexture::~GlLoneTexture() {
  if (textureId != 0)
    glDeleteTextures(1, &textureId);
}

Vec2U OpenGlRenderer::GlLoneTexture::size() const {
  return textureSize;
}

TextureFiltering OpenGlRenderer::GlLoneTexture::filtering() const {
  return textureFiltering;
}

TextureAddressing OpenGlRenderer::GlLoneTexture::addressing() const {
  return textureAddressing;
}

GLuint OpenGlRenderer::GlLoneTexture::glTextureId() const {
  return textureId;
}

Vec2U OpenGlRenderer::GlLoneTexture::glTextureSize() const {
  return textureSize;
}

Vec2U OpenGlRenderer::GlLoneTexture::glTextureCoordinateOffset() const {
  return Vec2U();
}

OpenGlRenderer::GlRenderBuffer::GlRenderBuffer() {
  glGenVertexArrays(1, &vertexArray);
}

OpenGlRenderer::GlRenderBuffer::~GlRenderBuffer() {
  for (auto const& texture : usedTextures) {
    if (auto gt = as<GlGroupedTexture>(texture.get()))
      gt->decrementBufferUseCount();
  }
  for (auto const& vb : vertexBuffers)
    glDeleteBuffers(1, &vb.vertexBuffer);
  glDeleteVertexArrays(1, &vertexArray);
}

void OpenGlRenderer::GlRenderBuffer::set(List<RenderPrimitive>& primitives) {
  for (auto const& texture : usedTextures) {
    if (auto gt = as<GlGroupedTexture>(texture.get()))
      gt->decrementBufferUseCount();
  }
  usedTextures.clear();

  auto oldVertexBuffers = take(vertexBuffers);

  List<GLuint> currentTextures;
  List<Vec2U> currentTextureSizes;
  size_t currentVertexCount = 0;
  glBindVertexArray(vertexArray);
  auto finishCurrentBuffer = [&]() {
    if (currentVertexCount > 0) {
      GlVertexBuffer vb;
      for (size_t i = 0; i < currentTextures.size(); ++i) {
        vb.textures.append(GlVertexBufferTexture{currentTextures[i], currentTextureSizes[i]});
      }
      vb.vertexCount = currentVertexCount;
      if (!oldVertexBuffers.empty()) {
        auto oldVb = oldVertexBuffers.takeLast();
        vb.vertexBuffer = oldVb.vertexBuffer;
        glBindBuffer(GL_ARRAY_BUFFER, vb.vertexBuffer);
        if (oldVb.vertexCount >= vb.vertexCount)
          glBufferSubData(GL_ARRAY_BUFFER, 0, accumulationBuffer.size(), accumulationBuffer.ptr());
        else
          glBufferData(GL_ARRAY_BUFFER, accumulationBuffer.size(), accumulationBuffer.ptr(), GL_STREAM_DRAW);
      } else {
        glGenBuffers(1, &vb.vertexBuffer);
        glBindBuffer(GL_ARRAY_BUFFER, vb.vertexBuffer);
        glBufferData(GL_ARRAY_BUFFER, accumulationBuffer.size(), accumulationBuffer.ptr(), GL_STREAM_DRAW);
      }

      vertexBuffers.emplace_back(std::move(vb));

      currentTextures.clear();
      currentTextureSizes.clear();
      accumulationBuffer.clear();
      currentVertexCount = 0;
    }
  };

  auto textureCount = useMultiTexturing ? MultiTextureCount : 1;
  auto addCurrentTexture = [&](TexturePtr texture) -> pair<uint8_t, Vec2F> {
    if (!texture)
      texture = whiteTexture;

    auto glTexture = as<GlTexture>(texture.get());
    GLuint glTextureId = glTexture->glTextureId();

    auto textureIndex = currentTextures.indexOf(glTextureId);
    if (textureIndex == NPos) {
      if (currentTextures.size() >= textureCount)
        finishCurrentBuffer();

      textureIndex = currentTextures.size();
      currentTextures.append(glTextureId);
      currentTextureSizes.append(glTexture->glTextureSize());
    }

    if (auto gt = as<GlGroupedTexture>(texture.get()))
      gt->incrementBufferUseCount();
    usedTextures.add(std::move(texture));

    return {float(textureIndex), Vec2F(glTexture->glTextureCoordinateOffset())};
  };

  auto appendBufferVertex = [&](RenderVertex const& v, uint8_t textureIndex, Vec2F textureCoordinateOffset, RenderVertex const& prev, RenderVertex const& next) {
    size_t off = accumulationBuffer.size();
    accumulationBuffer.resize(accumulationBuffer.size() + sizeof(GlRenderVertex));
    GlRenderVertex& glv = *(GlRenderVertex*)(accumulationBuffer.ptr() + off);
    glv.pos = v.screenCoordinate;
    glv.uv = v.textureCoordinate + textureCoordinateOffset;
    glv.color = v.color;
    glv.pack.vars.textureIndex = textureIndex;
    glv.pack.vars.fullbright = v.param1 > 0.0f;
    // Tell the vertex shader to round to the nearest pixel if the vertices form a straight
    // edge, to ensure sharpness with supersampling. If we rounded *all* vertex positions,
    // it'd cause slight visual issues with sprites rotating around a point.
    glv.pack.vars.rX = min(abs(glv.pos.x() - prev.screenCoordinate.x()), abs(glv.pos.x() - next.screenCoordinate.x())) < 0.001f;
    glv.pack.vars.rY = min(abs(glv.pos.y() - prev.screenCoordinate.y()), abs(glv.pos.y() - next.screenCoordinate.y())) < 0.001f;
    glv.pack.vars.unused = 0;
    ++currentVertexCount;
    return glv;
  };

  uint8_t textureIndex = 0;
  Vec2F textureOffset = {};
  for (auto& primitive : primitives) {
    if (auto tri = primitive.ptr<RenderTriangle>()) {
      tie(textureIndex, textureOffset) = addCurrentTexture(std::move(tri->texture));

      appendBufferVertex(tri->a, textureIndex, textureOffset, tri->c, tri->b);
      appendBufferVertex(tri->b, textureIndex, textureOffset, tri->a, tri->c);
      appendBufferVertex(tri->c, textureIndex, textureOffset, tri->b, tri->a);

    } else if (auto quad = primitive.ptr<RenderQuad>()) {
      tie(textureIndex, textureOffset) = addCurrentTexture(std::move(quad->texture));

      // = prev and next are altered - the diagonal across the quad is bad for the rounding check
      appendBufferVertex(quad->a, textureIndex, textureOffset, quad->d, quad->b);
      appendBufferVertex(quad->b, textureIndex, textureOffset, quad->a, quad->c); //
      appendBufferVertex(quad->c, textureIndex, textureOffset, quad->b, quad->d);

      appendBufferVertex(quad->a, textureIndex, textureOffset, quad->d, quad->b);
      appendBufferVertex(quad->c, textureIndex, textureOffset, quad->b, quad->d); //
      appendBufferVertex(quad->d, textureIndex, textureOffset, quad->c, quad->a);

    } else if (auto poly = primitive.ptr<RenderPoly>()) {
      if (poly->vertexes.size() > 2) {
        tie(textureIndex, textureOffset) = addCurrentTexture(std::move(poly->texture));

        for (size_t i = 1; i < poly->vertexes.size() - 1; ++i) {
            RenderVertex const& a = poly->vertexes[0],
                                b = poly->vertexes[i],
                                c = poly->vertexes[i + 1];
          appendBufferVertex(a, textureIndex, textureOffset, c, b);
          appendBufferVertex(b, textureIndex, textureOffset, a, c);
          appendBufferVertex(c, textureIndex, textureOffset, b, a);
        }
      }
    }
  }

  vertexBuffers.reserve(primitives.size() * 6);
  finishCurrentBuffer();

  for (auto const& vb : oldVertexBuffers)
    glDeleteBuffers(1, &vb.vertexBuffer);
}

bool OpenGlRenderer::logGlErrorSummary(String prefix) {
  if (GLenum error = glGetError()) {
    Logger::error("{}: ", prefix);
    do {
      if (error == GL_INVALID_ENUM) {
        Logger::error("GL_INVALID_ENUM");
      } else if (error == GL_INVALID_VALUE) {
        Logger::error("GL_INVALID_VALUE");
      } else if (error == GL_INVALID_OPERATION) {
        Logger::error("GL_INVALID_OPERATION");
      } else if (error == GL_INVALID_FRAMEBUFFER_OPERATION) {
        Logger::error("GL_INVALID_FRAMEBUFFER_OPERATION");
      } else if (error == GL_OUT_OF_MEMORY) {
        Logger::error("GL_OUT_OF_MEMORY");
      } else if (error == GL_STACK_UNDERFLOW) {
        Logger::error("GL_STACK_UNDERFLOW");
      } else if (error == GL_STACK_OVERFLOW) {
        Logger::error("GL_STACK_OVERFLOW");
      } else {
        Logger::error("<UNRECOGNIZED GL ERROR>");
      }
    } while ((error = glGetError()));
    return true;
  }
  return false;
}

void OpenGlRenderer::uploadTextureImage(PixelFormat pixelFormat, Vec2U size, uint8_t const* data) {
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

  Maybe<GLenum> internalFormat;
  GLenum format;
  GLenum type = GL_UNSIGNED_BYTE;
  if (pixelFormat == PixelFormat::RGB24)
    format = GL_RGB;
  else if (pixelFormat == PixelFormat::RGBA32)
    format = GL_RGBA;
  else if (pixelFormat == PixelFormat::BGR24)
    format = GL_BGR;
  else if (pixelFormat == PixelFormat::BGRA32)
    format = GL_BGRA;
  else {
    type = GL_FLOAT;
    if (pixelFormat == PixelFormat::RGB_F) {
      internalFormat = GL_RGB32F;
      format = GL_RGB;
    } else if (pixelFormat == PixelFormat::RGBA_F) {
      internalFormat = GL_RGBA32F;
      format = GL_RGBA;
    } else
      throw RendererException("Unsupported texture format in OpenGlRenderer::uploadTextureImage");
  }

  glTexImage2D(GL_TEXTURE_2D, 0, internalFormat.value(format), size[0], size[1], 0, format, type, data);
}

void OpenGlRenderer::flushImmediatePrimitives(Mat3F const& transformation) {
  if (m_immediatePrimitives.empty())
    return;

  m_immediateRenderBuffer->set(m_immediatePrimitives);
  m_immediatePrimitives.resize(0);
  renderGlBuffer(*m_immediateRenderBuffer, transformation);
}

auto OpenGlRenderer::createGlTexture(TextureAddressing addressing, TextureFiltering filtering, Vec2U size)
    ->RefPtr<GlLoneTexture> {
  auto glLoneTexture = make_ref<GlLoneTexture>();
  glLoneTexture->textureFiltering = filtering;
  glLoneTexture->textureAddressing = addressing;
  glLoneTexture->textureSize = size;

  glGenTextures(1, &glLoneTexture->textureId);
  if (glLoneTexture->textureId == 0)
    throw RendererException("Could not generate texture in OpenGlRenderer::createGlTexture");

  glBindTexture(GL_TEXTURE_2D, glLoneTexture->textureId);

  if (addressing == TextureAddressing::Clamp) {
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  } else {
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
  }

  if (filtering == TextureFiltering::Nearest) {
    glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  } else {
    glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  }

  return glLoneTexture;
}

auto OpenGlRenderer::createGlTexture(ImageView const& image, TextureAddressing addressing, TextureFiltering filtering)
    ->RefPtr<GlLoneTexture> {
  auto glLoneTexture = createGlTexture(addressing, filtering, image.size);
  
  if (!image.empty())
    uploadTextureImage(image.format, image.size, image.data);
      
  return glLoneTexture;
}

auto OpenGlRenderer::createGlRenderBuffer() -> shared_ptr<GlRenderBuffer> {
  auto glrb = make_shared<GlRenderBuffer>();
  glrb->whiteTexture = m_whiteTexture;
  glrb->useMultiTexturing = m_useMultiTexturing;
  return glrb;
}

void OpenGlRenderer::renderGlBuffer(GlRenderBuffer const& renderBuffer, Mat3F const& transformation) {
  for (auto const& vb : renderBuffer.vertexBuffers) {
    glUniformMatrix3fv(m_vertexTransformUniform, 1, GL_TRUE, transformation.ptr());

    if (m_currentEffect->includeVBTextures) {
      for (size_t i = 0; i < vb.textures.size(); ++i) {
        glUniform2f(m_textureSizeUniforms[i], vb.textures[i].size[0], vb.textures[i].size[1]);
        glActiveTexture(GL_TEXTURE0 + i);
        glBindTexture(GL_TEXTURE_2D, vb.textures[i].texture);
      }
    }

    for (auto const& p : m_currentEffect->textures) {
      if (p.second.textureValue) {
        glActiveTexture(GL_TEXTURE0 + p.second.textureUnit);
        glBindTexture(GL_TEXTURE_2D, p.second.textureValue->textureId);
      }
    }

    glBindBuffer(GL_ARRAY_BUFFER, vb.vertexBuffer);

    // check if these exist (might not in mod shaders) so we don't get a bunch of useless errors
#define APPLY_IF_VALID(Func, Arg1, ...) \
    if (Arg1 != -1) Func(Arg1 __VA_OPT__(,) __VA_ARGS__)

    APPLY_IF_VALID(glEnableVertexAttribArray, m_positionAttribute);
    APPLY_IF_VALID(glEnableVertexAttribArray, m_texCoordAttribute);
    APPLY_IF_VALID(glEnableVertexAttribArray, m_colorAttribute);
    APPLY_IF_VALID(glEnableVertexAttribArray, m_dataAttribute);

    APPLY_IF_VALID(glVertexAttribPointer,  m_positionAttribute, 2, GL_FLOAT,         GL_FALSE, sizeof(GlRenderVertex), (GLvoid*)offsetof(GlRenderVertex, pos));
    APPLY_IF_VALID(glVertexAttribPointer,  m_texCoordAttribute, 2, GL_FLOAT,         GL_FALSE, sizeof(GlRenderVertex), (GLvoid*)offsetof(GlRenderVertex, uv));
    APPLY_IF_VALID(glVertexAttribPointer,  m_colorAttribute,    4, GL_UNSIGNED_BYTE, GL_TRUE,  sizeof(GlRenderVertex), (GLvoid*)offsetof(GlRenderVertex, color));
    APPLY_IF_VALID(glVertexAttribIPointer, m_dataAttribute,     1, GL_INT,                     sizeof(GlRenderVertex), (GLvoid*)offsetof(GlRenderVertex, pack));
#undef APPLY_IF_VALID

    glDrawArrays(GL_TRIANGLES, 0, vb.vertexCount);
  }
}

//Assumes the passed effect program is currently in use.
void OpenGlRenderer::setupGlUniforms(Effect& effect, Vec2U screenSize) {
  m_positionAttribute = effect.getAttribute("vertexPosition");
  m_colorAttribute = effect.getAttribute("vertexColor");
  m_texCoordAttribute = effect.getAttribute("vertexTextureCoordinate");
  m_dataAttribute = effect.getAttribute("vertexData");

  m_textureUniforms.clear();
  m_textureSizeUniforms.clear();
  if (effect.includeVBTextures) {
    for (size_t i = 0; i < MultiTextureCount; ++i) {
      m_textureUniforms.append(effect.getUniform(strf("texture{}", i).c_str()));
      m_textureSizeUniforms.append(effect.getUniform(strf("textureSize{}", i).c_str()));
    }
  }
  m_screenSizeUniform = effect.getUniform("screenSize");
  m_vertexTransformUniform = effect.getUniform("vertexTransform");

  if (effect.includeVBTextures) {
    for (size_t i = 0; i < MultiTextureCount; ++i)
      glUniform1i(m_textureUniforms[i], i);
  }

  if (m_screenSizeUniform != -1)
    glUniform2f(m_screenSizeUniform, screenSize[0], screenSize[1]);

  GLint renderTargetSizeUniform = effect.getUniform("renderTargetSize");
  if (renderTargetSizeUniform != -1)
    glUniform2f(renderTargetSizeUniform, screenSize[0], screenSize[1]);

  GLint fullScreenSizeUniform = effect.getUniform("fullScreenSize");
  if (fullScreenSizeUniform != -1)
    glUniform2f(fullScreenSizeUniform, m_screenSize[0], m_screenSize[1]);

  for (auto const& gp : m_globalParameters) {
    GLint loc = effect.getUniform(gp.first);
    if (loc != -1)
      uploadUniformValue(loc, gp.second);
  }
  
  for (auto& param : effect.scriptables) {
    auto ptr = &param.second;
    auto mvalue = ptr->parameterValue;
    if (mvalue)
      uploadUniformValue(ptr->parameterUniform, mvalue.value());
  }
  
  for (auto& p : effect.textures) {
    // update texture sizes in case the texture was changed when the effect was inactive
    auto ptr = &p.second;
    if (ptr->textureSizeUniform != -1 && ptr->textureValue) {
      auto textureSize = ptr->textureValue->glTextureSize();
      glUniform2f(ptr->textureSizeUniform, textureSize[0], textureSize[1]);
    }
  }
}

RefPtr<OpenGlRenderer::GlFrameBuffer> OpenGlRenderer::getGlFrameBuffer(String const& id) {
  if (auto ptr = m_frameBuffers.ptr(id))
    return *ptr;
  else
    throw RendererException::format("Frame buffer '{}' does not exist", id);
}

void OpenGlRenderer::blitGlFrameBuffer(RefPtr<GlFrameBuffer> const& frameBuffer, bool const& useAlt) {
  auto srcSize = frameBuffer->currentSize;
  auto dstSize = m_currentViewportSize[0] > 0 ? m_currentViewportSize : m_screenSize;
  glBindFramebuffer(GL_READ_FRAMEBUFFER, (useAlt && frameBuffer->hasAlt) ? frameBuffer->altId : frameBuffer->id);
  glBlitFramebuffer(
    0, 0, srcSize[0], srcSize[1],
    0, 0, dstSize[0], dstSize[1],
    GL_COLOR_BUFFER_BIT, GL_NEAREST
  );
}

void OpenGlRenderer::switchGlFrameBuffer(RefPtr<GlFrameBuffer> const& frameBuffer) {
  if (m_currentFrameBuffer == frameBuffer && !frameBuffer->justSwapped)
    return;
  
  frameBuffer->justSwapped = false;
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, frameBuffer->id);
  m_currentFrameBuffer = frameBuffer;
}

GLint OpenGlRenderer::Effect::getAttribute(String const& name) {
  auto find = attributes.find(name);
  if (find == attributes.end()) {
    GLint attrib = glGetAttribLocation(program, name.utf8Ptr());
    attributes[name] = attrib;
    return attrib;
  }
  return find->second;
}

GLint OpenGlRenderer::Effect::getUniform(String const& name) {
  auto find = uniforms.find(name);
  if (find == uniforms.end()) {
    GLint uniform = glGetUniformLocation(program, name.utf8Ptr());
    uniforms[name] = uniform;
    return uniform;
  }
  return find->second;
}


}
