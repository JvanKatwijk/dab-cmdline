#
/*
 *    Copyright (C) 2024
 *    Jan van Katwijk (J.vanKatwijk@gmail.com)
 *    Lazy Chair Computing
 *
 *    Replaced Reed-Solomon-Decoder for Packet Data in 2024
 *    from Stefan Juhl (stefanjuhl75@gmail.com) by my own version
 *
 *    This file is part of DAB library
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
 */

#include	"dab-constants.h"
#include	"data-processor.h"
#include	"virtual-datahandler.h"
#include	"mot-handler.h"
#include	"tdc-datahandler.h"
#include	"mot-handler.h"
//#include	"adv-datahandler.h"
//	\class dataProcessor
//	The main function of this class is to ASSEMBLE the 
//	MSCdatagroups from the incoming packets
//	 and dispatch to the appropriate handler
#define	RSDIMS	12
#define	FRAMESIZE 188
//	fragmentsize == Length * CUSize
	dataProcessor::dataProcessor	(int16_t	bitRate,
	                                 packetdata	*pd,
	                                 API_struct	*p,
	                                 void		*ctx):
	                                     my_rsDecoder (8, 0435, 0, 1, 16) {
	this	-> bitRate		= pd -> bitRate;
	this	-> DSCTy		= pd -> DSCTy;
	this	-> appType		= pd -> appType;
	this	-> packetAddress	= pd -> packetAddress;
	this	-> DGflag		= pd -> DGflag;
	this	-> FEC_scheme		= pd -> FEC_scheme;
	this	-> bytesOut		= p -> bytesOut_Handler;

	AppVector. resize (RSDIMS * FRAMESIZE + 48);
	FECVector. resize (9 * 22);
	for (int i = 0; i < 9; i ++)
	   FEC_table [i] = false;
	fillPointer	= 0;
	fprintf (stderr, "** DBG: dataProcessor: appType=%d FEC=%d DSCTy=%d, addr\n", pd -> appType, FEC_scheme, pd -> DSCTy, pd -> packetAddress);
	switch (DSCTy) {
	   default:
	      fprintf (stderr, "DSCTy %d not supported\n", DSCTy);
	      my_dataHandler	= new virtual_dataHandler();
	      break;

	   case 5:
//	      if (appType == 0x44a)
//	         my_dataHandler. reset (new journalineController (mr));
//	      else
//	      if (appType == 1500)
//	         my_dataHandler = new adv_dataHandler ();	// a dummy one
//	      else
	      if (appType == 4)
	         my_dataHandler	= new tdc_dataHandler (appType,
	                                               bytesOut, ctx);
	      else {
	         fprintf (stderr, "DSCTy 5 with appType %d not supported\n",
	                                                           appType);
	         my_dataHandler	= new virtual_dataHandler();
	      }
	      break;

	   case 44:
//	      my_dataHandler. reset (new journalineController (mr));
	      break;

	   case 60:
	      my_dataHandler	= new motHandler (p -> motdata_Handler, ctx);
	      break;
	   
	}

	running. store (true);
	assembling	= false;
	last_cntIdx	= 0;
}
	dataProcessor::~dataProcessor () {
	running. store (false);
	delete		my_dataHandler;
}

void	dataProcessor::addtoFrame (uint8_t  *outV) {
//	There is - obviously - some exception, that is
//	when the DG flag is on and there are no datagroups for DSCTy5
	if (!running. load ()) {
	   return;
	}
	if ((this -> DSCTy == 5) &&
	    (this -> DGflag))	// no datagroups
	      handleTDCAsyncstream (outV, 24 * bitRate);
	   else
	      handlePackets (outV, 24 * bitRate);
}
//
void	dataProcessor::handlePackets (uint8_t *data, int16_t length) {
	while (running. load ()) {
//	pLength is in bits
	   int32_t pLength = (getBits_2 (data, 0) + 1) * 24 * 8;
	   if (length < pLength)	// be on the safe side
	      return;

	   const uint16_t paddr = getBits (data, 6, 10);
	   if ((paddr == 1022) || FEC_scheme)
	      handleRSPacket (data);
	   else
              handlePacket (data);
//
//	prepare for the next round
	   length -= pLength;
	   if (length < 24) {
	      return;
	   }
	   data = &(data [pLength]);
	}
}

void	dataProcessor::handlePacket (uint8_t *vec) {
static int expected_cntidx = 0;
	uint8_t Length	= (getBits (vec, 0, 2) + 1) * 24;
	if (!check_CRC_bits (vec, Length * 8)) {
//	   fprintf (stderr, "crc fails %d\n", Length);
//	   assembling	= false;
	   return;
	}
//	fprintf (stderr, "packet crc OK %d\n", Length);

//	TS 300 401 5.3.2.0
//	Continuity index:
	uint8_t cntIdx	= getBits (vec, 2, 2);
//	First/Last flag:
	uint8_t flflg	= getBits (vec, 4, 2);
//	Packet address
	uint16_t paddr	= getBits (vec, 6, 10);
//	Useful data length
	uint8_t udlen	= getBits (vec, 17, 7); 

	if (paddr != packetAddress)	// wrong address
	   return;

//	just wait for the next one
        if ((cntIdx == last_cntIdx) && (flflg != 2))
           return;

	if (cntIdx != (last_cntIdx + 1) % 4) {
//	   fprintf (stderr, "packet cntIdx %d expected %d address %d\n",
//	                                     cntIdx, last_cntIdx, paddr);
//      packet is OK, so try to process it
//      which obviously  only makes sense if flflg == 2,
           assembling = false;
        }

	last_cntIdx = cntIdx;

        if (udlen > Length - 5) {
           fprintf (stderr, "packet udlen %d is larger than max payload %d\n",
                       udlen, Length - 5);
           assembling = false;
           return;
        }

	switch (flflg) {
	   case 2:  // First data group packet
	      series. resize (udlen * 8);
	      for (uint16_t i = 0; i < udlen * 8; i ++)
	         series [i] = vec [3 * 8 + i];
	      assembling	= true;
	      return;

	   case 0:    // Intermediate data group packet
	      if (!assembling)
	         return;
	      {  int currentLength = series. size ();
	         if (currentLength + udlen * 8 > 4 * 8192) {
	            assembling = false;
//	            fprintf (stderr, "too large???\n");
	            return;
	         }
	         series. resize (currentLength + udlen * 8);
	         for (int i = 0; i < udlen * 8; i ++) 
	            series [currentLength + i] = vec [3 * 8 + i];
	      }
	      return;

	   case 1:  // Last data group packet
	      if (assembling) {
	         int currentLength = series. size ();
	         if (currentLength + udlen * 8 > 8 * 8220) {
	            assembling = false;
//	            fprintf (stderr, "too large???\n");
	            return;
	         }
	         series. resize (currentLength + udlen * 8);
	         for (int i = 0; i < udlen * 8; i ++)
	            series [currentLength + i] = vec [3 * 8 + i];
//
//	Note, we are sending the UNPROCESSED mscdatagroup to the
//	appropriate handler
	         if (series. size () > 0)
	            my_dataHandler	-> add_mscDatagroup (series);
	         series. resize (0);
	         assembling = false;
	      }
	      return;

	      case 3: { // Single packet, mostly padding
	         series. resize (udlen * 8);
	         for (int i = 0; i < udlen * 8; i ++)
	            series [i] = vec [3 * 8 + i];
	         if (series. size () > 0)
	            my_dataHandler -> add_mscDatagroup (series);
	         series. resize (0);
	         assembling = false;
              }
	      return;

	      default:	// cannot happen
	         return;
	   }
}
//
//	we try to ensure that when the RS packages are read in, we
//	have exactly RSDIMS * FRAMESIZE uint's read
void	dataProcessor::handleRSPacket (uint8_t  *vec) {
int32_t pLength		= (getBits_2 (vec, 0) + 1) * 24;
uint16_t address	= getBits (vec, 6, 10);

	if (!running)
	   return;
//	we differentiate between the "data" packets and the "RS" packets
//	The "order" is first RSDIMS * FRAMESIZE packet elements
//	with data, next 9 * 22 bytes RS data
	if ((pLength == 24) && (address == 1022)) {	// RS packet
	   uint8_t counter = getBits (vec, 2, 4);
	   if (counter < 9) {		// so hoort het
	      registerFEC (vec, counter);
	      if ((counter == 8) && FEC_complete ()) {
	         processRS (AppVector, FECVector);
	         handle_RSpackets (AppVector);
	         clear_FECtable ();
	         fillPointer = 0;
	      }
	   }
	   else
	      fprintf (stderr, "Foute counter: %d\n", counter);
	}
	else {
//	addPacket checks the size and sets fillPointer to 0 if erroneous
	   fillPointer = addPacket (vec, AppVector, fillPointer);
	}
}

void	dataProcessor::clear_FECtable () {
	for (int i = 0; i < 9; i ++)
	   FEC_table [i] = false;
}
//
//	addPacket basically packs the sequence of bits into a sequence
//	of bytes, for processing by the RS decoder
//	Of course, we check for overflow
int	dataProcessor::addPacket (uint8_t *vec,
	                          std::vector<uint8_t> &theBuffer,
	                          int fillPointer) {
	int16_t	packetLength	= (getBits_2 (vec, 0) + 1) * 24;

//	Assert theBuffer. size () == RDIMS * FRAMESIZE + 48
	if ((uint32_t)fillPointer + packetLength > theBuffer. size ()) {
	   clear_FECtable ();
	   return 0;
	}

	for (int i = 0; i < packetLength; i ++) {
	   uint8_t temp = 0;
	   for (int j = 0; j < 8; j ++)
	      temp = (temp << 1) | (vec [i * 8 + j] == 0 ? 0 : 1);
	   if ((uint32_t)fillPointer + i >= theBuffer. size ())
	      fprintf (stderr, "%d is too large\n", fillPointer + i);
	   else
	      theBuffer [fillPointer + i] = temp;
	}
	return fillPointer + packetLength;
}
//
//	The output of the RS decoding is a vector with a sequence
//	of packets, first dispatch and separate the packet sequence
//	into its elements
//
//	the package size of the last package may be oversized
//	and filled with 0, so, if needed, adjust


static
uint8_t bitList [] = {0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01};

void	dataProcessor::handle_RSpackets (const std::vector<uint8_t> &vec) {
	for (int baseP = 0; baseP < RSDIMS * FRAMESIZE; ) {
	   int16_t packetLength = (((vec [baseP] & 0xc0) >> 6) + 1) * 24;
//	   handle_RSpacket (&(vec. data ()) [baseP], packetLength);
	   std::vector<uint8_t> bitData (packetLength * 8);
	   for (int i = 0; i < packetLength; i ++) {
//	      uint8_t temp = packet [i];
	      uint8_t temp = vec [baseP + i];
	      for (int j = 0; j < 8; j ++) {
	         uint8_t theBit = (temp & bitList [j]) == 0 ? 0 : 1;
	         bitData [8 * i + j] = theBit;
	      }
	   }
	   handlePacket (bitData. data ());
	   baseP += packetLength;
	}
}
//
//	The RS data is with packed bytes, while the basis infrastructure
//	is with bit sequences, so to keep things simple, we just
//	transform the byte sequence into a bit sequence
void	dataProcessor::handle_RSpacket (uint8_t *packet, int16_t packetLength) {
std::vector<uint8_t> bitData (packetLength * 8);
	for (int i = 0; i < packetLength; i ++) {
	   uint8_t temp = packet [i];
	   for (int j = 0; j < 8; j ++) {
	      uint8_t theBit = (temp & bitList [j]) == 0 ? 0 : 1;
	      bitData [8 * i + j] = theBit;
	   }
	}
	handlePacket (bitData. data ());
}
//
//	as it tuns out, the FEC data packages are arriving in order,
//	so it would have been sufficient just to wait until the
//	package with counter '8' was seen
void	dataProcessor::registerFEC (uint8_t *vec, int cnt) {
	if (cnt < 0 || cnt > 8)
	   return;		// garbage data
	for (int i = 0; i < 22; i ++) {
	   uint8_t temp = 0;
	   for (int j = 0; j < 8; j ++)
	      temp = (temp << 1) | vec [16 + 8 * i + j];
	   FECVector [cnt * 22 + i] = temp;
	}
	FEC_table [cnt] = true;
}

bool	dataProcessor::FEC_complete () {
	for (int i = 0; i < 9; i ++)
	   if (!FEC_table [i])
	      return false;
	return true;
}
//
//
//	Really no idea what to do here
void	dataProcessor::handleTDCAsyncstream (uint8_t *data,
	                                              int32_t length) {
int16_t	packetLength	= (getBits_2 (data, 0) + 1) * 24;
int16_t	continuityIndex	= getBits_2 (data, 2);
int16_t	firstLast	= getBits_2 (data, 4);
int16_t	address		= getBits   (data, 6, 10);
uint16_t command	= getBits_1 (data, 16);
int16_t	usefulLength	= getBits_7 (data, 17);

	(void)	length;
	(void)	packetLength;
	(void)	continuityIndex;
	(void)	firstLast;
	(void)	address;
	(void)	command;
	(void)	usefulLength;
	if (!check_CRC_bits (data, packetLength * 8))
	   return;
}
//
//	To keep things simple, we abstract from the rs decoding
//	by providing - as separate vectors - the RSDIMS * FRAMESIZE
//	app data values and the 9 * 22 RS data values
//	The appData vector is overwritten with the corrected data
//
void	dataProcessor::processRS (std::vector<uint8_t> &appData,
	                          const std::vector<uint8_t> &RSdata) {
static
uint8_t table [RSDIMS][FRAMESIZE + 16];
uint8_t rsOut	[FRAMESIZE];
	if (!running. load ())
	   return;
//	Assert appdata . size () == RSDIMS * FRAMESIZE + 48
//	Assert RSdata. size () == 9 * 22;
	for (int i = 0; i < RSDIMS * FRAMESIZE; i ++)
	   table [i % RSDIMS][i / RSDIMS] = appData [i];
	for (int i = 0; i <  (int)(RSdata. size ()); i ++)
	   table [i % RSDIMS] [FRAMESIZE + i / RSDIMS] = RSdata [i];

	for (int i = 0; i < RSDIMS; i ++) {
	   int xx = my_rsDecoder. dec (table [i], rsOut, 51);
	   (void)xx;
//	   fprintf (stderr, "rs decoder says %d\n", xx);
	   for (int j = 0; j < FRAMESIZE; j ++)
	      table [i][j] = rsOut [j];
	}
//
//	copy the table back to the vector
	for (int i = 0; i < RSDIMS * FRAMESIZE; i ++)
	   appData [i] = table [i % RSDIMS][i / RSDIMS];
}


