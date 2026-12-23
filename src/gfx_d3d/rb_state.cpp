// gfx_d3d/rb_state.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/r_state.h"
#include "gfx_d3d/r_rendertarget.h"
#include "gfx_d3d/rb_backend.h"

// Store 1401B9900  gfx_d3d/rb_state.cpp:157
// The 2D commands' scene viewport: the whole display.
void RB_InitSceneViewport()
{
	gfxCmdBufSourceState.sceneViewport.x = 0;
	gfxCmdBufSourceState.sceneViewport.y = 0;
	gfxCmdBufSourceState.sceneViewport.width = data_144432668;
	gfxCmdBufSourceState.sceneViewport.height = data_14443266C;
}
