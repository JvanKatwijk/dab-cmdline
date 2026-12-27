#
/*
 *    Copyright (C) 2013 .. 2026
 *    Jan van Katwijk (J.vanKatwijk@gmail.com)
 *    Lazy Chair Computing
 *
 *    This file is part of the DAB-library
 *
 *    DAB-library is free software; you can redistribute it and/or modify
 *    it under the terms of the GNU General Public License as published by
 *    the Free Software Foundation; either version 2 of the License, or
 *    (at your option) any later version.
 *
 *    DAB-library is distributed in the hope that it will be useful,
 *    but WITHOUT ANY WARRANTY; without even the implied warranty of
 *    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *    GNU General Public License for more details.
 *
 *    You should have received a copy of the GNU General Public License
 *    along with DAB-library; if not, write to the Free Software
 *    Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 *
 *	Once the bits are "in", interpretation and manipulation
 *	should reconstruct the data blocks.
 *	Ofdm_decoder is called once every Ts samples, and
 *	its invocation results in 2 * Tu bits
 */
#include	<algorithm>
#include	"ofdm-decoder.h"
#include	"phasetable.h"
#include	"freq-interleaver.h"
#include	"dab-params.h"

static inline
float	square (float a) { 
        return a * a;
}
 
static inline  
float   compute_avg     (float oldVal, float newVal, float Alpha) {
        return (1 - Alpha) * oldVal + Alpha * newVal;
}

/**
  */
	ofdmDecoder::ofdmDecoder	(RingBuffer<std::complex<float>> *iqBuffer):
	                                     my_fftHandler (get_T_u (), false),
	                                     myMapper    () {

        this    -> iqBuffer             = iqBuffer;
	this	-> T_s			= get_T_s ();
	this	-> T_u			= get_T_u ();
	this	-> nrBlocks		= get_L ();
	this	-> carriers		= get_carriers ();
	this	-> T_g			= T_s - T_u;

	this	-> snr			= 5;
	fftBuffer.		resize (T_u);
	sigmaSQ_Vector.		resize (T_u),
	meanLevelVector.	resize (T_u),
	meanPowerVector.	resize (T_u),
	phaseReference.		resize (T_u);

	sqrt_2				= sqrt (2) / 2;
	meanValue			= -1.0f;
	
	cnt				= 0;
}

	ofdmDecoder::~ofdmDecoder	() {
}

void	ofdmDecoder::processBlock_0 (std::complex<float> *buffer) {
	memcpy (fftBuffer. data (), buffer,
	                      T_u * sizeof (std::complex<float>));

	my_fftHandler. fft (fftBuffer);
/**
  *	we are now in the frequency domain, and we keep the carriers
  *	as coming from the FFT as phase reference.
  */
	memcpy (phaseReference. data (),
	               fftBuffer. data (), T_u * sizeof (std::complex<float>));
}

#define	MAX_VITERBI	127

#define ALPHA   0.05f
static inline
Complex normalize (const std::complex<float> &V) {
float length = jan_abs (V);
        if (length < 0.0001)
           return std::complex<float> (0.001, 0.001);
        return std::complex<float> (V) / length; 
}

void	ofdmDecoder::decode (std::complex<float> *buffer,
	                             int32_t blkno, int16_t *ibits) {
#ifdef _MSC_VER
std::complex<float> *conjVector = (std::complex<float> *)_alloca(T_u*sizeof(std::complex<float>));
#else
std::complex<float> conjVector [T_u];
#endif

float	sum	= 0;
float	scaler	= 10;
	memcpy (fftBuffer. data (), &(buffer[T_g]),
                                       T_u * sizeof (std::complex<float>));
/**
  *	first step: do the FFT
  */
	my_fftHandler. fft (fftBuffer);

	float leftNoise		= 0;
	float rightNoise	= 0;
	int range		= T_u - carriers - 40;
	for (int c = T_u / 2 + 30; c < T_u - carriers / 2 - 10 ; c ++)
	   leftNoise += std::abs (fftBuffer [c]);
	for (int c =  carriers / 2 + 10; c < T_u / 2 - 30; c ++)
	   rightNoise += std::abs (fftBuffer [c]);
	float noiseValue	= (leftNoise + rightNoise) / (2 * range);

	float signalValue	= 0;
	for (int c = T_u - carriers / 2; c <= T_u + carriers / 2; c ++) {
	   if (c % T_u != 0) {
	      float ss = std::abs (fftBuffer [c % T_u]);
	      if (isnan (ss)) {
	         fftBuffer [c % T_u] = std::complex<float> (0, 0);
	         fprintf (stderr, "Q");
	      }
	      signalValue	+= std::abs (fftBuffer [c % T_u]);
	   }
	}
	signalValue	/= carriers;

	if (noiseValue != 0) {
	   float local_snr =
	             10 * log10 (signalValue / noiseValue + 0.0001);
//	   snr		= local_snr;
	   snr		= 0.9 * snr + 0.1 * local_snr;
	}
/**
  *	a little optimization: we do not interchange the
  *	positive/negative frequencies to their right positions.
  *	The de-interleaving understands this
  *	Note that from here on, we are only interested in the
  *	"carriers" useful carriers of the FFT output
  */
	for (int i = 0; i < carriers; i ++) {
	   int16_t	index	= myMapper. mapIn (i);
	   if (index < 0) 
	      index += T_u;
/**
  *	decoding is computing the phase difference between
  *	carriers with the same index in subsequent blocks.
  *	The carrier of a block is the reference for the carrier
  *	on the same position in the next block
  */
	   std::complex<float> current	= fftBuffer [index];
           conjVector [index]		= current;
	   std::complex<float> prevS	= phaseReference [index];
           std::complex<float> fftBin	= current * normalize (conj (prevS));

//	The viterbi decoder expects values in the range 0 .. 255,
//	we present values -127 .. 127 (easy with depuncturing)
	
	   float fftBinPower	= std::norm (fftBin);
	   meanPowerVector [i] =
	           compute_avg (meanPowerVector [i], fftBinPower, ALPHA);

	   float binAbsLevel	= jan_abs (fftBin) * sqrt_2;
	   float binAbsInv	= 1.0 / binAbsLevel;
	   meanLevelVector [i] =
	           compute_avg (meanLevelVector [i], binAbsLevel, ALPHA);

	   float d_x	=  abs (real (fftBin)) -
	                               meanLevelVector [i] * binAbsInv;
	   float d_y	=  abs (imag (fftBin)) -
	                               meanLevelVector [i] * binAbsInv;
	   float sigmaSQ	= d_x * d_x + d_y * d_y;
	   sigmaSQ_Vector [i] =
	             compute_avg (sigmaSQ_Vector [i], sigmaSQ, ALPHA);
	   float amplifier	= sqrt (abs (fftBin) * abs (prevS)) *
	                                             meanPowerVector [i];
	   amplifier	/= sigmaSQ_Vector [i];
	   amplifier	/= 1.0 / snr + 3;

	   std::complex<float> R1 = normalize (fftBin) * amplifier;
//	scaler (due to old-dab)
	   scaler	= -100 / meanValue;
	   ibits [i]	= std::clamp ((int)(real (R1) * scaler),
	                                          -MAX_VITERBI, MAX_VITERBI);
	   ibits [carriers + i] =
	                  std::clamp ((int)(imag (R1) * scaler),
	                                          -MAX_VITERBI, MAX_VITERBI);;
	   sum		+= std::abs (R1);

	}
	meanValue	= compute_avg (meanValue, sum / carriers, 0.1);

	memcpy (phaseReference. data (),
	          fftBuffer. data (), T_u * sizeof (std::complex<float>));
//	From time to time we show the constellation of block 2.
//	Note that we do it in two steps since the
//	fftbuffer contained low and high at the ends
//	and we maintain that format
	if ((blkno == 2) && (iqBuffer != nullptr)) {
	   if (++cnt > 7) {
	      iqBuffer	-> putDataIntoBuffer (&conjVector [0],
	                                      carriers / 2);
	      iqBuffer	-> putDataIntoBuffer (&conjVector [T_u - 1 - carriers / 2],
	                                      carriers / 2);
	      cnt = 0;
	   }
	}
}

