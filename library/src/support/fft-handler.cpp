#
/*
 *    Copyright (C) 2008 .. 2020
 *    Jan van Katwijk (J.vanKatwijk@gmail.com)
 *    Lazy Chair Computing
 *
 *    This file is part of the dab library
 *
 *    dab library is free software; you can redistribute it and/or modify
 *    it under the terms of the GNU General Public License as published by
 *    the Free Software Foundation; either version 2 of the License, or
 *    (at your option) any later version.
 *
 *    dab library is distributed in the hope that it will be useful,
 *    but WITHOUT ANY WARRANTY; without even the implied warranty of
 *    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *    GNU General Public License for more details.
 *
 *    You should have received a copy of the GNU General Public License
 *    along with dab library; if not, write to the Free Software
 *    Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */
#include	"fft-handler.h"
#include	<cstring>

	fftHandler::fftHandler	(int size, bool dir) {
	this	-> size		= size;
	this	-> dir		= dir;

	fftVector		= (std::complex<float> *)
	                          fftwf_malloc (sizeof (std::complex<float>) * size);
	plan			= fftwf_plan_dft_1d (size,
	                           reinterpret_cast <fftwf_complex *>(fftVector),
                                   reinterpret_cast <fftwf_complex *>(fftVector),
	                           dir ? FFTW_BACKWARD : FFTW_FORWARD,
	                           FFTW_ESTIMATE);
}

	fftHandler::~fftHandler	() {
	fftwf_destroy_plan (plan);
	fftwf_free (fftVector);
}

void	fftHandler::fft		(std::vector<std::complex<float>> &v) {
	fft (v. data ());
}

void	fftHandler::fft		(std::complex<float>  *v) {
	for (int i = 0; i < size; i ++)
	   fftVector [i] = v [i];
	fftwf_execute (plan);
	if (dir)
	   for (int i = 0; i < size; i ++)
	      v [i] = fftVector [i] / (float)size;
	else
	   for (int i = 0; i < size; i ++)
	      v [i] = fftVector [i];
}

