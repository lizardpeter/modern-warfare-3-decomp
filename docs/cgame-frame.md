# The client frame (Store multiplayer)

How one frame of the Store build's client runs, from the frame wait to the drawn view: what reads the clock, where
the user command is made and where the view comes from. Addresses are the Store build's (`iw5mp_ship`); names are
from `records/names.tsv`. The enhanced build's changes to frame timing are marked with their patch.

## Order

    Com_Frame
      frame wait to com_maxfps (P0022: a precise cadence on the performance counter)
      msec = com_frameTime - old one (predictive: com_frameTime 144AC55E4 is the frame's planned end, smoothed over
             3 frames)
      CL_RunOncePerClientFrame 1400CF880 (msec, frametime_base)
        Live_Frame, R_SyncGpu (unless already this frame), IN_Frame (unless already this frame)
        cls.frametime, cls.realtime += msec, frame_msec = msec clamped 1..200
        P0032: cls.realtime kept in microseconds too (how far past com_frameTime the frame really is)
      Com_EventLoop (window messages; P0024 times key events by the raw input thread)
      CL_Frame 1400CD0E0
        CL_SetCGameTime 1400C7110: cl.serverTime = cls.realtime + serverTimeDelta, nudged toward the snapshots
        CL_CreateCmdsDuringConnection 1400C80A0 (only while connecting)
        CL_SendCmd 1400C9C80 -> CL_WritePacket 1400C9D80 (at most cl_maxpackets a second, 32 commands a packet)
      SCR_UpdateFrame 1400D4750
        CG_DrawActiveFrame 14006F410 (cg.time = cl.serverTime)
          CG_ProcessSnapshots 1400A9450 -> CG_SetFrameInterpolation 140092050
            (P0032: entities blend at the render time T_r, not cl.serverTime)
          CL_Input 1400C9230: IN_Frame (once), CL_CreateNewCommands 1400C8110 -> CreateCmd 1400CA1D0
            (the original: one command a frame stamped cl.serverTime; P0033: commands at 5 ms ticks)
          CG_PredictPlayerState 1400A0EF0 -> CG_PredictPlayerState_Internal 1400A1420: Pmove through the newest
            command, replaying at most 127 from the ring of 128
          CalcViewValues 140074E60: refdef from the predicted state
            (P0032: the view moved on to T_r by the predicted velocity, enhanced/cgame_mp/cg_view_hook.cpp)
            (P0043, with Vulkan: from the angles of this frame's mouse movement, not the newest command's)
          sound listener, scene, draw
        CL_SendCmd again when the cgame frame wasn't drawn (1400C80E0 makes the command there)

## Time

- `com_frameTime`, `cls.realtime`, `cl.serverTime`, `cg.time` and command times are whole milliseconds. The original
  reads them from `timeGetTime` (`Sys_Milliseconds` 14033CFE0); P0032 reads the performance counter and adds the
  fraction where things are drawn (`CL_RenderTime`, enhanced/client_mp/cl_main_mp.cpp).
- `cl.serverTime` is corrected toward the snapshots by CL_SetCGameTime in small steps (P0032 slews those over a
  snapshot interval for drawing) and reset on a big difference.

## Commands and movement

- The original makes one command per frame, so movement (Pmove, run in steps of each command's msec, at most 66)
  is integrated in steps of the frame time, and the 128-command ring covers 128 frames (B0026, B0028).
- P0033 makes them at fixed 5 ms ticks of `cl.serverTime`: every frame still runs CreateCmd (the view follows the
  mouse each frame), and one command is stored per tick passed, angles interpolated between the frames around it,
  buttons held since the last command. Prediction then ends at the newest tick, up to 5 ms before `cl.serverTime`,
  and the view is carried forward from there to T_r.
