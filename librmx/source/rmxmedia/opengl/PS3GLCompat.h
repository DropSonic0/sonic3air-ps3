
#pragma once

#if defined(RMX_PLATFORM_PS3)

#include <PSGL/psgl.h>

void ps3DrawArrays(GLenum mode, GLint first, GLsizei count);

#define glDrawArrays ps3DrawArrays

#endif
