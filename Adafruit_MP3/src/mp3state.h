/*
 * Glue for this port, not part of the Helix sources.
 *
 * The decoder needs about 24 KB of state. Helix keeps it in static arrays inside
 * buffers.cpp, which means every decoder shares one set and only one can work at
 * a time. This header puts the same members in one block, so the object that
 * owns the decoder can hold the memory. AllocateBuffers() fills the pointers in
 * MP3DecInfo with the addresses of these members.
 */

#ifndef _MP3STATE_H
#define _MP3STATE_H

#include "coder.h"

typedef struct _MP3DecoderState {
	MP3DecInfo info;
	FrameHeader fh;
	SideInfo si;
	ScaleFactorInfo sfi;
	HuffmanInfo hi;
	DequantInfo di;
	IMDCTInfo mi;
	SubbandInfo sbi;
} MP3DecoderState;

#endif
