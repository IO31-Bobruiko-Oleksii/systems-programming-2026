##
## Decoder of the 3-bit FreeRTOS priority code of the QPF_TRACEPINS build (LR5).
## Install:  mkdir -p ~/.local/share/libsigrokdecode/decoders && cp -r tools/pulseview/ao_trace ~/.local/share/libsigrokdecode/decoders/
##

'''
Shows which QP/C active object runs, from the three trace pins (priority of the task that is
switched in; 0 is the idle task).
'''

from .pd import Decoder
