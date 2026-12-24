// The JPEG pictures the game downloads, enhanced (P0044): libjpeg-turbo 3.2.2 instead of the game's stb_image 1.29.
//
// ui/ui_screenshot.cpp shows other players' screenshots, their thumbnails and the message of the day's picture through these
// two functions, and nothing else in the exe reads a JPEG. The original trusts the file: a color table with too many codes runs
// over the return address (B0047), and a wide picture is written outside the texture (B0048). It can't read progressive
// or gray JPEGs either.
#include "../../external/config/libjpeg-turbo-3.2.2/iw5_jpeg.h"

namespace {

using TexelOffset = unsigned int (*)(unsigned int x, unsigned int y, unsigned int width, unsigned int height,
                                     unsigned int bytesPerTexel, unsigned int mips);
using WriteTexel = void (*)(unsigned char *texel, unsigned char r, unsigned char g, unsigned char b);

struct Texture
{
	unsigned char *texels;
	unsigned int width, height;
	int left, top;  // where the picture's corner goes; left is negative for one that is wider than the texture's shape
	unsigned int mips;
	TexelOffset offset;
	WriteTexel write;
};

// B0048: what falls outside the texture is left out. The viewer shows the middle of a wide picture (it works out the visible
// part from the same negative left edge), which is what remains.
void WriteLine(void *context, unsigned int line, const unsigned char *rgb, unsigned int count)
{
	const Texture &to = *static_cast<const Texture *>(context);
	const long long y = static_cast<long long>(to.top) + line;
	if (y < 0 || y >= to.height)
		return;
	for (unsigned int i = 0; i < count; i++, rgb += 3)
	{
		const long long x = static_cast<long long>(to.left) + i;
		if (x >= 0 && x < to.width)
			to.write(to.texels + to.offset(static_cast<unsigned int>(x), static_cast<unsigned int>(y), to.width, to.height, 4,
			                               to.mips), rgb[0], rgb[1], rgb[2]);
	}
}

}  // namespace

extern "C" {

// Store 14021B560: the picture's size and number of planes. 0 for one the function below can't read.
int lib_stb_image_stbi_jpeg_info_from_memory(const unsigned char *buffer, int length, int *x, int *y, int *planes)
{
	int width, height, count;
	if (!buffer || length <= 0 || !iw5_jpeg_info(buffer, static_cast<unsigned int>(length), &width, &height, &count))
		return 0;
	if (x)
		*x = width;
	if (y)
		*y = height;
	if (planes)
		*planes = count;
	return 1;
}

// Store 14021BE60, the game's own addition to stb_image: the picture into a texture, through the caller's functions for where
// a texel is and how it is stored. Returns the texture, or null for a picture that is damaged or larger than it.
unsigned char *stbi_jpeg_load_from_memory_swizzle(const unsigned char *buffer, int length, unsigned char *texels,
	unsigned int width, unsigned int height, int left, int top, int bytesPerTexel, unsigned int mips, TexelOffset offset,
	WriteTexel write)
{
	if (!buffer || length <= 0 || !texels || bytesPerTexel != 4)
		return nullptr;
	Texture to = {texels, width, height, left, top, mips, offset, write};
	return iw5_jpeg_read(buffer, static_cast<unsigned int>(length), width, height, WriteLine, &to) ? texels : nullptr;
}

}
