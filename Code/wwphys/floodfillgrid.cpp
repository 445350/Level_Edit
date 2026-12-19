/*
**	Command & Conquer Renegade(tm)
**	Copyright 2025 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

/***********************************************************************************************
 ***              C O N F I D E N T I A L  ---  W E S T W O O D  S T U D I O S               ***
 ***********************************************************************************************
 *                                                                                             *
 *                 Project Name : LevelEdit                                                    *
 *                                                                                             *
 *                     $Archive:: /Commando/Code/wwphys/floodfillgrid.cpp        $*
 *                                                                                             *
 *                       Author:: Patrick Smith                                                *
 *                                                                                             *
 *                     $Modtime:: 6/16/00 11:51a                                              $*
 *                                                                                             *
 *                    $Revision:: 3                                                           $*
 *                                                                                             *
 *---------------------------------------------------------------------------------------------*
 * Functions:                                                                                  *
 * - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - */

#include "floodfillgrid.h"
#include <algorithm>
#include <math.h>
//#include "utils.h"
#include "aabox.h"
#include "colmath.h"
#include "colmathaabox.h"


///////////////////////////////////////////////////////////////////////
//
//	FloodfillGridClass
//
///////////////////////////////////////////////////////////////////////
FloodfillGridClass::FloodfillGridClass (void)
	:	m_Grid (NULL),
		m_BoxExtent (0, 0, 0),
		m_CellSize (0, 0),
		m_CellsX (0),
		m_CellsY (0),
		m_WorldMin (0, 0),
		m_WorldMax (0, 0),
		m_FineSize (0, 0),
		m_FineX (0),
		m_FineY (0),
		m_NextSeq (0)
{
	return ;
}


///////////////////////////////////////////////////////////////////////
//
//	~FloodfillGridClass
//
///////////////////////////////////////////////////////////////////////
FloodfillGridClass::~FloodfillGridClass (void)
{
	Reset ();
	return ;
}


///////////////////////////////////////////////////////////////////////
//
//	Reset
//
///////////////////////////////////////////////////////////////////////
void
FloodfillGridClass::Reset (void)
{
	if (m_Grid != NULL) {
		delete [] m_Grid;
		m_Grid = NULL;
	}
	m_CellsX	= 0;
	m_CellsY	= 0;
	m_Fine.clear ();
	m_FineX	= 0;
	m_FineY	= 0;
	m_CellSize.X	= 0;
	m_CellSize.Y	= 0;
	return ;
}


///////////////////////////////////////////////////////////////////////
//
//	Initialize
//
///////////////////////////////////////////////////////////////////////
void
FloodfillGridClass::Initialize
(
	const Vector3 &box_extents,
	const Vector3 &min_extents,
	const Vector3 &max_extents
)
{
	Reset ();

	m_BoxExtent = box_extents;
	m_WorldMin.X = min_extents.X;
	m_WorldMin.Y = min_extents.Y;
	m_WorldMax.X = max_extents.X;
	m_WorldMax.Y = max_extents.Y;

	//
	//	Modify the min and max so they are multiples of the box extents
	//
	Vector3 box_size = box_extents * 2.0F;
	m_WorldMin.X = (int(m_WorldMin.X / box_size.X) * box_size.X) - box_extents.X;
	m_WorldMin.Y = (int(m_WorldMin.Y / box_size.Y) * box_size.Y) - box_extents.Y;
	m_WorldMax.X = (int(m_WorldMax.X / box_size.X) * box_size.X) + box_extents.X;
	m_WorldMax.Y = (int(m_WorldMax.Y / box_size.Y) * box_size.Y) + box_extents.Y;

	//
	//	Calcuate the grid dimensions
	//
	m_CellSize.X	= box_extents.X * 32;
	m_CellSize.Y	= box_extents.Y * 32;
	m_CellsX	= ((m_WorldMax.X - m_WorldMin.X) / m_CellSize.X) + 1;
	m_CellsY	= ((m_WorldMax.Y - m_WorldMin.Y) / m_CellSize.Y) + 1;
	
	//
	//	Allocate the grid
	//
	m_Grid = new FloodfillBoxClass *[m_CellsX * m_CellsY];
	::memset (m_Grid, 0, sizeof (FloodfillBoxClass *) * m_CellsX * m_CellsY);

	//
	//
	m_FineSize.X	= box_size.X;
	m_FineSize.Y	= box_size.Y;
	m_FineX			= int ((m_WorldMax.X - m_WorldMin.X) / m_FineSize.X) + 2;
	m_FineY			= int ((m_WorldMax.Y - m_WorldMin.Y) / m_FineSize.Y) + 2;
	m_Fine.assign (size_t (m_FineX) * size_t (m_FineY), std::vector<FloodfillBoxClass *> ());
	m_NextSeq		= 0;
	return ;
}


///////////////////////////////////////////////////////////////////////
//
//
///////////////////////////////////////////////////////////////////////
int
FloodfillGridClass::Fine_Index_X (float x) const
{
	float f = (float)::floor ((x - m_WorldMin.X) / m_FineSize.X);
	if (f < 0) return 0;
	if (f > float (m_FineX - 1)) return m_FineX - 1;
	return int (f);
}

int
FloodfillGridClass::Fine_Index_Y (float y) const
{
	float f = (float)::floor ((y - m_WorldMin.Y) / m_FineSize.Y);
	if (f < 0) return 0;
	if (f > float (m_FineY - 1)) return m_FineY - 1;
	return int (f);
}

void
FloodfillGridClass::Fine_Add (FloodfillBoxClass *box)
{
	Vector3 pos = box->Get_Position ();
	m_Fine[size_t (Fine_Index_Y (pos.Y)) * m_FineX + Fine_Index_X (pos.X)].push_back (box);
	return ;
}

void
FloodfillGridClass::Fine_Remove (FloodfillBoxClass *box)
{
	Vector3 pos = box->Get_Position ();
	std::vector<FloodfillBoxClass *> &bucket = m_Fine[size_t (Fine_Index_Y (pos.Y)) * m_FineX + Fine_Index_X (pos.X)];
	for (size_t index = 0; index < bucket.size (); index ++) {
		if (bucket[index] == box) {
			bucket.erase (bucket.begin () + index);
			break;
		}
	}
	return ;
}


static bool
Grid_Order_Less (FloodfillBoxClass *a, FloodfillBoxClass *b)
{
	if (a->Get_Grid_Cell () != b->Get_Grid_Cell ()) {
		return a->Get_Grid_Cell () < b->Get_Grid_Cell ();
	}
	return a->Get_Grid_Seq () > b->Get_Grid_Seq ();
}


///////////////////////////////////////////////////////////////////////
//
//	Collect_Boxes
//
///////////////////////////////////////////////////////////////////////
void
FloodfillGridClass::Collect_Boxes (const AABoxClass &vol)
{
	m_CollectionList.Delete_All ();
	Collect_Boxes_Into (vol, m_Found);
	for (size_t index = 0; index < m_Found.size (); index ++) {
		m_CollectionList.Add (m_Found[index]);
	}
	return ;
}


///////////////////////////////////////////////////////////////////////
//
//
///////////////////////////////////////////////////////////////////////
void
FloodfillGridClass::Collect_Boxes_Into (const AABoxClass &vol, std::vector<FloodfillBoxClass *> &found) const
{
	int min_cell_x = 0;
	int min_cell_y = 0;
	int max_cell_x = 0;
	int max_cell_y = 0;

	Point_To_Cell ((vol.Center - vol.Extent), &min_cell_x, &min_cell_y);
	Point_To_Cell ((vol.Center + vol.Extent), &max_cell_x, &max_cell_y);

	AABoxClass bounding_box;
	bounding_box.Extent = m_BoxExtent;

	//
	//
	int fine_min_x = max (Fine_Index_X (vol.Center.X - vol.Extent.X - m_BoxExtent.X) - 1, 0);
	int fine_max_x = min (Fine_Index_X (vol.Center.X + vol.Extent.X + m_BoxExtent.X) + 1, m_FineX - 1);
	int fine_min_y = max (Fine_Index_Y (vol.Center.Y - vol.Extent.Y - m_BoxExtent.Y) - 1, 0);
	int fine_max_y = min (Fine_Index_Y (vol.Center.Y + vol.Extent.Y + m_BoxExtent.Y) + 1, m_FineY - 1);

	found.clear ();
	for (int fine_y = fine_min_y; fine_y <= fine_max_y; fine_y ++) {
		for (int fine_x = fine_min_x; fine_x <= fine_max_x; fine_x ++) {
			const std::vector<FloodfillBoxClass *> &bucket = m_Fine[size_t (fine_y) * m_FineX + fine_x];
			for (size_t index = 0; index < bucket.size (); index ++) {
				FloodfillBoxClass *curr_box = bucket[index];
				int cell = curr_box->Get_Grid_Cell ();
				int cell_x = cell % m_CellsX;
				int cell_y = cell / m_CellsX;
				if (cell_x < min_cell_x || cell_x > max_cell_x || cell_y < min_cell_y || cell_y > max_cell_y) {
					continue;
				}
				bounding_box.Center = curr_box->Get_Position ();

				//
				//	Does this box overlap the collection volume?
				//
				if (CollisionMath::Overlap_Test (vol, bounding_box) != CollisionMath::OUTSIDE) {
					found.push_back (curr_box);
				}
			}
		}
	}

	std::sort (found.begin (), found.end (), Grid_Order_Less);
	return ;
}


///////////////////////////////////////////////////////////////////////
//
//	Find_Box
//
///////////////////////////////////////////////////////////////////////
FloodfillBoxClass *
FloodfillGridClass::Find_Box  (const Vector3 &pos)
{	
	int index = Get_Cell_Index (pos);

	FloodfillBoxClass *box = NULL;
	AABoxClass bounding_box;
	bounding_box.Extent = m_BoxExtent;

	//
	//
	int fine_min_x = max (Fine_Index_X (pos.X - m_BoxExtent.X) - 1, 0);
	int fine_max_x = min (Fine_Index_X (pos.X + m_BoxExtent.X) + 1, m_FineX - 1);
	int fine_min_y = max (Fine_Index_Y (pos.Y - m_BoxExtent.Y) - 1, 0);
	int fine_max_y = min (Fine_Index_Y (pos.Y + m_BoxExtent.Y) + 1, m_FineY - 1);
	for (int fine_y = fine_min_y; fine_y <= fine_max_y; fine_y ++) {
		for (int fine_x = fine_min_x; fine_x <= fine_max_x; fine_x ++) {
			const std::vector<FloodfillBoxClass *> &bucket = m_Fine[size_t (fine_y) * m_FineX + fine_x];
			for (size_t slot = 0; slot < bucket.size (); slot ++) {
				FloodfillBoxClass *curr_box = bucket[slot];
				if (curr_box->Get_Grid_Cell () != index) {
					continue;
				}
				if (box != NULL && curr_box->Get_Grid_Seq () < box->Get_Grid_Seq ()) {
					continue;
				}
				bounding_box.Center = curr_box->Get_Position ();

				//
				//	Is the point inside this box?
				//
				if (	(WWMath::Fabs(pos.X - bounding_box.Center.X) <= bounding_box.Extent.X) &&
						(WWMath::Fabs(pos.Y - bounding_box.Center.Y) <= bounding_box.Extent.Y) &&
						(WWMath::Fabs(pos.Z - bounding_box.Center.Z) <= bounding_box.Extent.Z))
				{
					box = curr_box;
				}
			}
		}
	}

	return box;
}


///////////////////////////////////////////////////////////////////////
//
//	Convert_To_AABox - converts a floodfill box into an AABox
//
///////////////////////////////////////////////////////////////////////
AABoxClass
FloodfillGridClass::Convert_To_AABox(FloodfillBoxClass * floodbox)
{
	return AABoxClass(floodbox->Get_Position(),m_BoxExtent);
}

///////////////////////////////////////////////////////////////////////
//
//	Compute_Box_Count - counts the number of boxes that overlap into
// the specified AABox
//
///////////////////////////////////////////////////////////////////////
int
FloodfillGridClass::Compute_Box_Count(const AABoxClass & vol)
{
	int min_cell_x = 0;
	int min_cell_y = 0;
	int max_cell_x = 0;
	int max_cell_y = 0;

	Point_To_Cell ((vol.Center - vol.Extent), &min_cell_x, &min_cell_y);
	Point_To_Cell ((vol.Center + vol.Extent), &max_cell_x, &max_cell_y);

	AABoxClass bounding_box;
	bounding_box.Extent = m_BoxExtent;

	int count = 0;

	//
	//	Loop over all the cells this volume touches
	//
	for (int cell_y = min_cell_y; cell_y <= max_cell_y; cell_y ++) {
		for (int cell_x = min_cell_x; cell_x <= max_cell_x; cell_x ++) {
			
			//
			//	Loop over all the objects in this cell
			//
			FloodfillBoxClass *curr_box = m_Grid[cell_y * m_CellsX + cell_x];
			for (; curr_box != NULL; curr_box = curr_box->Get_Grid_Link ()) {
				bounding_box.Center = curr_box->Get_Position ();				

				//
				//	Does this box overlap the collection volume?
				//
				if (CollisionMath::Overlap_Test (vol, bounding_box) != CollisionMath::OUTSIDE) {
					count++;
				}
			}
		}
	}

	return count;
}



