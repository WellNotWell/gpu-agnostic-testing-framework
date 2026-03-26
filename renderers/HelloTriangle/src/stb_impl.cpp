// This file exists solely to compile the stb_image_write implementation.
// Keeping it isolated prevents the large STB implementation block from
// interfering with any Windows / Direct3D headers in other translation units.
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
