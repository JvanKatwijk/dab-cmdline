#
/*
 *    Copyright (C) 2020 .. 2024
 *    Jan van Katwijk (J.vanKatwijk@gmail.com)
 *    Lazy Chair Computing
 *
 *    This file is part of the Qt-DAB program
 *
 *    Qt-DAB is free software; you can redistribute it and/or modify
 *    it under the terms of the GNU General Public License as published by
 *    the Free Software Foundation; either version 2 of the License, or
 *    (at your option) any later version.
 *
 *    Qt-DAB is distributed in the hope that it will be useful,
 *    but WITHOUT ANY WARRANTY; without even the implied warranty of
 *    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *    GNU General Public License for more details.
 *
 *    You should have received a copy of the GNU General Public License
 *    along with Qt-DAB; if not, write to the Free Software
 *    Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 *
 *    Use the fdk-aac library.
 */
#include	"mp4processor.h"

#include	<cstring>
#include	"charsets.h"
#include	"fdk-aac.h"

//
/**k
  *	For interpreting the HeAAC frames we have the faad decoder
  *	and the fdk-aac decoder
  */
	fdkAAC::fdkAAC (audioOut_t soundOut, void *userData) {
	this	-> soundOut	= soundOut;
	this	-> userData	= userData;
	handle			= aacDecoder_Open (TT_MP4_LOAS, 1);
	working			= false;
	if (handle == nullptr)
	   return;
//	Enable the decoder's built-in error concealment.
	aacDecoder_SetParam (handle, AAC_CONCEAL_METHOD, 1);
	working			= true;
	lastRate		= 48000;
}

	fdkAAC::~fdkAAC () {
	if (working)
	   aacDecoder_Close (handle);
}

int16_t	fdkAAC::MP42PCM (stream_parms *sp,
	                 uint8_t   packet [],
	                 int16_t   packetLength) {
uint32_t	packet_size;
AAC_DECODER_ERROR err;
uint8_t		*ptr	= packet;
INT_PCM 	decode_buf [8 * sizeof (INT_PCM) * 2048];
INT_PCM		*bufp	= &decode_buf [0];
int		output_size	= 8 * 2048; 

	if (!working)
	   return -1;

	if ((packet [0] != 0x56)  || ((packet [1] >> 5) != 7)) {
	   return -2;
	}

	packet_size  = (((packet [1] & 0x1F) << 8) | packet [2]) + 3;
	if (packet_size != (uint32_t)packetLength) {
	   return -3;
	}

	uint32_t	valid_size = packet_size;
	err = aacDecoder_Fill (handle, &ptr, &packet_size, &valid_size);
	if (err != AAC_DEC_OK) {
	   return -4;
	}

	err = aacDecoder_DecodeFrame (handle,
	                              bufp,
		                      output_size, 0);
	if (err == AAC_DEC_NOT_ENOUGH_BITS) {
	   return -5;
	}

	if (err != AAC_DEC_OK)  {
	   return -6 ;
	}

	CStreamInfo *info = aacDecoder_GetStreamInfo (handle);
	if ((info == nullptr) ||  (info -> sampleRate <= 0))
	   return -7;

	int16_t *buffer = (int16_t *)alloca (2 * info -> frameSize *
	                                              sizeof (int16_t));
	if (info -> numChannels == 2) {		// default for DAB+
	   lastRate	= info	-> sampleRate;
	   for (int i = 0; i < 2 * info -> frameSize; i ++) {
	      buffer [i] = ((int16_t *)bufp) [i];
	   }
	}
	else
	if (info -> numChannels == 1) {
	   lastRate	= info -> sampleRate;
	   for (uint16_t i = 0; i < info -> frameSize; i ++) {
	      buffer [2 * i]	= ((int16_t *)bufp) [i];
	      buffer [2 * i + 1] = buffer [2 * i];
	   }

	}
	else {
	   return -8;
	}
	if (soundOut != nullptr)
	   (soundOut)(buffer, 2 * info -> frameSize, lastRate, 
	                                 info -> numChannels == 2, userData);
	return 0;
}

