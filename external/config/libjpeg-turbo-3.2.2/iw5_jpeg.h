/* The JPEG pictures the game downloads (enhanced/mjpeg/stb_image.cpp), read by libjpeg-turbo 3.2.2. This repo's own. */
#pragma once
#ifdef __cplusplus
extern "C" {
#endif

/* The size of a picture that iw5_jpeg_read takes, from its header; 0 when it isn't one. */
int iw5_jpeg_info(const unsigned char *data, unsigned length, int *width, int *height, int *planes);

/* Read a picture of at most max_width by max_height. Once all of it has been read and found whole, line is called for each of
   its lines, from the top, with red, green and blue bytes. 1, or 0 and no line at all. */
int iw5_jpeg_read(const unsigned char *data, unsigned length, unsigned max_width, unsigned max_height,
                  void (*line)(void *context, unsigned y, const unsigned char *rgb, unsigned width), void *context);

#ifdef __cplusplus
}
#endif
