#
/*
 *    Copyright (C) 2013 .. 2017
 *    Jan van Katwijk (J.vanKatwijk@gmail.com)
 *    Lazy Chair Computing
 *
 *    This file is part of the DAB library
 *
 *    DAB library is free software; you can redistribute it and/or modify
 *    it under the terms of the GNU General Public License as published by
 *    the Free Software Foundation; either version 2 of the License, or
 *    (at your option) any later version.
 *
 *    DAB library is distributed in the hope that it will be useful,
 *    but WITHOUT ANY WARRANTY; without even the implied warranty of
 *    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *    GNU General Public License for more details.
 *
 *    You should have received a copy of the GNU General Public License
 *    along with DAB library; if not, write to the Free Software
 *    Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 *
 * 	File reader:
 *	For the (former) files with 8 bit raw data from the
 *	dabsticks
 */
#include        <stdio.h>
#include        <unistd.h>
#include        <stdlib.h>
#include        <fcntl.h>
#include        <sys/time.h>
#include        <time.h>
#include        <cstring>
#include        "rawfiles.h"
#include        "device-exceptions.h"

static inline
int64_t         getMyTime       () {
struct timeval  tv;

        gettimeofday (&tv, NULL);
        return ((int64_t)tv. tv_sec * 1000000 + (int64_t)tv. tv_usec);
}


#define	__BUFFERSIZE	16 * 32768
//
//
	rawFiles::rawFiles (std::string f, bool repeater) {
	fileName	= f;
	this	-> repeater	= repeater;
	_I_Buffer	= new RingBuffer<std::complex<float>>(__BUFFERSIZE);
	filePointer	= fopen (f. c_str (), "rb");
	if (filePointer == nullptr) {
	   delete _I_Buffer;
	   throw OpeningFileFailed (f.c_str(),strerror(errno));
	}

	for (int i = 0; i < 256; i ++) {
           mapTable [i] = ((float)i - 127.38) / 128.0;
	}
	this	-> eofHandler	= nullptr;
	this	-> userData	= nullptr;
	running. store (false);
}

	rawFiles::rawFiles (std::string f,
	                    double fileOffsetInSeconds,
	                    device_eof_callback_t eofHandler,
	                    void * userData) {
	fileName	= f;
	this	-> repeater = false;
	_I_Buffer	= new RingBuffer<std::complex<float>>(__BUFFERSIZE);
	filePointer	= fopen (f. c_str (), "rb");
	if (filePointer == NULL) {
	   delete _I_Buffer;
	   throw OpeningFileFailed(f.c_str(),strerror(errno));
	}
//      the offset 127.38f is due to the input data comes usually from
//      an  SDR stick which has its DC offset a bit shifted from ideal
//      (from old-dab)

	for (int i = 0; i < 256; i ++) {
           mapTable [i] = ((float)i - 127.38) / 128.0;
	}

//	currPos = (int64_t)(fileOffsetInSeconds * 2048000.0 * 2.0 );
//	fseek (filePointer, currPos, SEEK_SET);
	this	-> eofHandler	= eofHandler;
	this	-> userData	= userData;
	running. store (false);
}

	rawFiles::~rawFiles () {
	if (running. load ()) {
	   running. store (false);
	   workerHandle. join ();
	   fclose (filePointer);
	}
	delete _I_Buffer;
}

bool	rawFiles::restartReader	(int32_t frequency) {
	(void)frequency;
	workerHandle = std::thread (&rawFiles::run, this);
	running. store (true);
	return true;
}

void	rawFiles::stopReader	() {
       if (running. load ()) {
	   running. store (false);
           workerHandle. join ();
	}
}

int32_t	rawFiles::getSamples	(std::complex<float> *V, int32_t size) {
int32_t	amount;

	if (filePointer == NULL)
	   return 0;

	while ((_I_Buffer -> GetRingBufferReadAvailable ()) < size)
	   usleep (100);

	amount	= _I_Buffer -> getDataFromBuffer (V, size);
	return amount;
}

int32_t	rawFiles::Samples () {
	return _I_Buffer -> GetRingBufferReadAvailable ();
}
//
//	The actual interface to the filereader is in a separate thread
//
void	rawFiles::run () {
int32_t	t, i;
std::complex<float>	*bi;
int32_t	bufferSize	= 32768;
int64_t	period;
int64_t	nextStop;
bool	eofReached	= false;

	running. store (true);
	period		= (32768 * 1000) / (2 * 2048);	// full IQś read
	fprintf (stderr, "Period = %ld\n", period);
	bi		= new std::complex<float> [bufferSize];
	nextStop	= getMyTime ();
	while (running. load ()) {
	   while (_I_Buffer -> WriteSpace () < bufferSize + 10) {
	      if (!running. load ())
	         break;
	      usleep (100);
	   }

	   nextStop	+= period;
	   t = readBuffer (bi, bufferSize);
	   if (t < bufferSize) {
	      for (i = t; i < bufferSize; i ++)
	          bi [i] = std::complex<float> (0, 0);
	      t = bufferSize;
	      eofReached	= true;
	   }

	   _I_Buffer -> putDataIntoBuffer (bi, t);
	   if (eofReached && repeater) {
	      fprintf (stderr, "eof reached, restart\n");
	      fseek (filePointer, 0, SEEK_SET);
//	      fseek (filePointer, currPos, SEEK_SET);
	      eofReached = false;
	   }
	   else
	   if (eofReached && eofHandler != nullptr) {
	      eofReached = false;
	      eofHandler (userData);
	   }
	   else
	   if (eofReached)
	      break;

	   if (nextStop - getMyTime () > 0)
	      usleep (nextStop - getMyTime ());
	}
	fprintf (stderr, "taak voor replay eindigt hier\n");
}
/*
 *	length is number of samples that we read.
 */
int32_t	rawFiles::readBuffer (std::complex<float> *data, int32_t nrSamples) {
uint8_t temp [2 * nrSamples];
	int nrValues =
	        fread (temp,  2 * sizeof (uint8_t), nrSamples, filePointer);
	for (int i = 0; i < nrValues; i ++)
	   data [i] = std::complex <float> (mapTable [temp [2 * i]],
	                                    mapTable [temp [2 * i + 1]]);
//	currPos		+= 2 * nrValues;
	if (nrValues < nrSamples) {
//	   fseek (filePointer, 0, SEEK_SET);
//	   DEBUG_PRINT ("End of file, restarting\n");
	}
	return	nrValues;
}
