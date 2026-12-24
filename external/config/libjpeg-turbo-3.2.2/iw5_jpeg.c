/* Pictures from the network, so every byte may have been chosen to do harm. Every error of the library ends in setjmp's second
   return, where all its memory is freed; nothing of a picture is shown before all of it was read. */
#include <setjmp.h>
#include <stddef.h>
#include <string.h>
#include "jinclude.h"
#include "jpeglib.h"
#include "jerror.h"
#include "iw5_jpeg.h"

typedef struct {
    struct jpeg_error_mgr library;  /* first: the library only knows this part */
    jmp_buf stop;
} Errors;

static void on_error(j_common_ptr jpeg)
{
    longjmp(((Errors *)jpeg->err)->stop, 1);
}

static void on_message(j_common_ptr jpeg, int level)
{
    /* the library goes on with a gray rest when the file is cut short or its codes make no sense. The game's own reader
       refuses both. Other warnings (stray bytes between markers) don't touch the picture. */
    if (level < 0 && (jpeg->err->msg_code == JWRN_JPEG_EOF || jpeg->err->msg_code == JWRN_HUFF_BAD_CODE))
        on_error(jpeg);
}

static void no_output(j_common_ptr jpeg) {}

static void too_many_scans(j_common_ptr jpeg)
{
    /* a small file can ask for the whole picture to be gone over thousands of times */
    if (((j_decompress_ptr)jpeg)->input_scan_number > 100)
        ERREXIT(jpeg, JERR_CANT_SUSPEND);
}

/* up to the first scan; what the library could read but isn't built for, or the game has no use for, is an error */
static void read_header(j_decompress_ptr jpeg, const unsigned char *data, unsigned length)
{
    jpeg_create_decompress(jpeg);
    jpeg_mem_src(jpeg, data, length);
    jpeg_read_header(jpeg, TRUE);
    if (jpeg->num_components != 1 && jpeg->num_components != 3 || jpeg->data_precision != 8 || jpeg->arith_code)
        ERREXIT(jpeg, JERR_CONVERSION_NOTIMPL);
}

static void start(j_decompress_ptr jpeg, Errors *e)
{
    memset(jpeg, 0, sizeof *jpeg);
    jpeg->err = jpeg_std_error(&e->library);
    e->library.error_exit = on_error;
    e->library.emit_message = on_message;
    e->library.output_message = no_output;
}

int iw5_jpeg_info(const unsigned char *data, unsigned length, int *width, int *height, int *planes)
{
    struct jpeg_decompress_struct jpeg;
    Errors e;
    start(&jpeg, &e);
    if (setjmp(e.stop)) {
        jpeg_destroy_decompress(&jpeg);
        return 0;
    }
    read_header(&jpeg, data, length);
    *width = (int)jpeg.image_width;
    *height = (int)jpeg.image_height;
    *planes = jpeg.num_components;
    jpeg_destroy_decompress(&jpeg);
    return 1;
}

int iw5_jpeg_read(const unsigned char *data, unsigned length, unsigned max_width, unsigned max_height,
                  void (*line)(void *context, unsigned y, const unsigned char *rgb, unsigned width), void *context)
{
    struct jpeg_decompress_struct jpeg;
    struct jpeg_progress_mgr progress = {too_many_scans};
    Errors e;
    start(&jpeg, &e);
    if (setjmp(e.stop)) {
        jpeg_destroy_decompress(&jpeg);
        return 0;
    }
    read_header(&jpeg, data, length);
    if (jpeg.image_width > max_width || jpeg.image_height > max_height)
        ERREXIT(&jpeg, JERR_BUFFER_SIZE);
    jpeg.progress = &progress;
    jpeg.out_color_space = JCS_RGB;
    jpeg_start_decompress(&jpeg);
    JSAMPARRAY rows = (*jpeg.mem->alloc_sarray)((j_common_ptr)&jpeg, JPOOL_IMAGE, jpeg.output_width * 3, jpeg.output_height);
    while (jpeg.output_scanline < jpeg.output_height)
        jpeg_read_scanlines(&jpeg, rows + jpeg.output_scanline, jpeg.output_height - jpeg.output_scanline);
    /* jpeg_finish_decompress would free the lines; it only reads on to the end marker first, as this does */
    while (!jpeg_input_complete(&jpeg))
        jpeg_consume_input(&jpeg);
    for (JDIMENSION y = 0; y < jpeg.output_height; y++)
        line(context, y, rows[y], jpeg.output_width);
    jpeg_destroy_decompress(&jpeg);
    return 1;
}
