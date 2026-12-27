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
 *                 Project Name : WWPhys                                                       *
 *                                                                                             *
 *                     $Archive:: /Commando/Code/wwphys/pscene_vis.cpp                        $*
 *                                                                                             *
 *              Original Author:: Greg Hjelstrom                                               *
 *                                                                                             *
 *                      $Author:: Greg_h                                                      $*
 *                                                                                             *
 *                     $Modtime:: 10/23/01 8:35p                                              $*
 *                                                                                             *
 *                    $Revision:: 47                                                          $*
 *                                                                                             *
 *---------------------------------------------------------------------------------------------*
 * Functions:                                                                                  *
 *   PhysicsSceneClass::Release_Vis_Resources -- Releases resources used by the VIS code       *
 *   PhysicsSceneClass::Reset_Vis -- Sets the internal vis reset flag.                         *
 *   PhysicsSceneClass::Validate_Vis -- Clears the internal vis reset flag                     *
 *   PhysicsSceneClass::Internal_Vis_Reset -- Resets the vis system if needed                  *
 *   PhysicsSceneClass::Get_Vis_Camera -- returns a pointer (ref-counted) to the vis camera    *
 *   PhysicsSceneClass::Get_Vis_Gerd -- returns a pointer to the VIS Gerd                      *
 *   PhysicsSceneClass::Show_Vis_Window -- Makes the vis render window visible to the user     *
 *   PhysicsSceneClass::Is_Vis_Window_Visible -- Returns status of the vis render window       *
 *   PhysicsSceneClass::Get_Static_Light_Count -- returns the number of static lights          *
 *   PhysicsSceneClass::Generate_Vis_For_Light -- generate a PVS for the specified light       *
 *   PhysicsSceneClass::Update_Vis -- Performs a vis sample from the given coord system        *
 *   PhysicsSceneClass::Vis_Render_And_Scan -- Renders the scene and scans for visible objects *
 *   PhysicsSceneClass::Vis_Debug_Render -- Renders the same way VIS does                      *
 *   PhysicsSceneClass::Generate_Vis_Statistics_Report -- Stats about the visibility in the le *
 *   PhysicsSceneClass::Optimize_Visibility_Data -- combines and removes redundant vis data    *
 *   PhysicsSceneClass::Merge_Vis_Sector_IDs -- Merges two sector ID's                         *
 *   PhysicsSceneClass::Merge_Vis_Object_IDs -- combines two vis object ID's                   *
 * - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - */


#include "pscene.h"
#include "staticaabtreecull.h"
#include "dynamicaabtreecull.h"
#include "staticphys.h"
#include "lightcull.h"
#include "camera.h"
#include "vertmaterial.h"
#include "shader.h"
#include "visrendercontext.h" 
#include "visoptimizationcontext.h"
#include "visoptprogress.h"
#include "light.h"
#include "visrasterizer.h"
#include <chrono>
#include "wwparallel.h"
#include "staticaabtreecull.h"
#include "staticphys.h"
#include "hlod.h"
#include "boxrobj.h"
#include "lightphys.h"
#include "rawfile.h"
#include "chunkio.h"
#include "vistable.h"
#include <unordered_set>
#include <atomic>
#include <algorithm>
#include <mutex>
#include <unordered_map>
#include <vector>



/************************************************************************************
**
** PhysicsSceneClass Visibility system
**
************************************************************************************/


void PhysicsSceneClass::Enable_Vis(bool onoff)
{
	VisEnabled = onoff;
}

void PhysicsSceneClass::Invert_Vis(bool onoff)
{
	VisInverted = onoff;
}

void PhysicsSceneClass::Set_Vis_Quick_And_Dirty(bool onoff)
{
	VisQuickAndDirty = onoff;
}

void PhysicsSceneClass::Enable_Vis_Sector_Display(bool onoff)
{
	VisSectorDisplayEnabled = onoff;
}

void PhysicsSceneClass::Enable_Vis_Sector_History_Display(bool onoff)
{
	VisSectorHistoryEnabled = onoff;
}

void PhysicsSceneClass::Enable_Vis_Sector_Fallback(bool onoff)
{
	VisSectorFallbackEnabled = onoff;
}

void PhysicsSceneClass::Enable_Backface_Occluder_Debug(bool onoff)
{
	BackfaceDebugEnabled = onoff;
}

void PhysicsSceneClass::Set_Vis_Grid_Display_Mode(int mode)
{
	VisGridDisplayMode = mode;
}

bool PhysicsSceneClass::Is_Vis_Enabled(void)
{
	return VisEnabled;
}

bool PhysicsSceneClass::Is_Vis_Inverted(void)
{
	return VisInverted;
}

bool PhysicsSceneClass::Is_Vis_Quick_And_Dirty(void)
{
	return VisQuickAndDirty;
}

bool PhysicsSceneClass::Is_Vis_Sector_Display_Enabled(void)
{
	return VisSectorDisplayEnabled;
}

bool PhysicsSceneClass::Is_Vis_Sector_History_Display_Enabled(void)
{
	return VisSectorHistoryEnabled;
}

bool PhysicsSceneClass::Is_Vis_Sector_Fallback_Enabled(void)
{
	return VisSectorFallbackEnabled;
}

bool PhysicsSceneClass::Is_Backface_Occluder_Debug_Enabled(void)
{
	return BackfaceDebugEnabled;
}

int PhysicsSceneClass::Get_Vis_Grid_Display_Mode(void)
{
	return VisGridDisplayMode;
}

void PhysicsSceneClass::Vis_Grid_Debug_Reset_Node(void)
{ 
	DynamicObjVisSystem->Debug_Reset_Node(); 
}

bool PhysicsSceneClass::Vis_Grid_Debug_Enter_Parent(void)			
{ 
	return DynamicObjVisSystem->Debug_Enter_Parent(); 
}

bool PhysicsSceneClass::Vis_Grid_Debug_Enter_Sibling(void)			
{ 
	return DynamicObjVisSystem->Debug_Enter_Sibling(); 
}
	
bool PhysicsSceneClass::Vis_Grid_Debug_Enter_Front_Child(void)		
{ 
	return DynamicObjVisSystem->Debug_Enter_Front_Child(); 
}

bool PhysicsSceneClass::Vis_Grid_Debug_Enter_Back_Child(void)		
{ 
	return DynamicObjVisSystem->Debug_Enter_Back_Child(); 
}

bool PhysicsSceneClass::Is_Vis_Sector_Missing(void)
{
	return VisSectorMissing;
}

int PhysicsSceneClass::Allocate_Vis_Object_ID(int count /* = 1*/)
{
	return VisTableManager.Allocate_Vis_Object_ID(count);
}

int PhysicsSceneClass::Allocate_Vis_Sector_ID(int count /* = 1*/)
{
	return VisTableManager.Allocate_Vis_Sector_ID(count);
}

int PhysicsSceneClass::Get_Vis_Table_Size(void)
{
	Internal_Vis_Reset();
	return VisTableManager.Get_Vis_Table_Size();
}

int PhysicsSceneClass::Get_Vis_Table_Count(void)
{
	Internal_Vis_Reset();
	return VisTableManager.Get_Vis_Table_Count();
}

int PhysicsSceneClass::Force_Vis_Object_IDs(const int * ids, int count)
{
	Internal_Vis_Reset();
	int updated = 0;
	for (int sector = 0; sector < VisTableManager.Get_Vis_Table_Count(); sector++) {
		VisTableClass * original = VisTableManager.Get_Vis_Table(sector);
		if (original == NULL) continue;
		VisTableClass * table = new VisTableClass(*original);
		original->Release_Ref();
		for (int index = 0; index < count; index++) {
			if (ids[index] >= 0 && ids[index] < table->Get_Bit_Count()) table->Set_Bit(ids[index], true);
		}
		StaticCullingSystem->Propogate_Hierarchical_Visibility(table);
		VisTableManager.Update_Vis_Table(sector, table);
		table->Release_Ref();
		updated++;
	}
	return updated;
}

void PhysicsSceneClass::Compute_Vis_Sample_Point(const CameraClass & camera,Vector3 * set_point)
{
	WWASSERT(set_point != NULL);
	if (!VisSamplePointLocked) {
		float nearz,farz;
		camera.Get_Clip_Planes(nearz,farz);
		Matrix3D::Transform_Vector(camera.Get_Transform(),Vector3(0,0,-nearz-0.05f),set_point);
	} else {
		*set_point = LockedVisSamplePoint;
	}
}

VisTableClass * PhysicsSceneClass::Get_Vis_Table(int vis_sector_id)
{
	return VisTableManager.Get_Vis_Table(vis_sector_id);
}

VisTableClass * PhysicsSceneClass::Get_Vis_Table(const Vector3 & point)
{
	int vis_id = StaticCullingSystem->Get_Vis_Sector_ID(point);
	return VisTableManager.Get_Vis_Table(vis_id);
}

VisTableClass * PhysicsSceneClass::Get_Vis_Table(const CameraClass & camera)
{
	Vector3 sample_point;
	Compute_Vis_Sample_Point(camera,&sample_point);
	return Get_Vis_Table(sample_point);
}

VisTableClass * PhysicsSceneClass::Get_Vis_Table_For_Rendering(const CameraClass & camera)
{
	// Decompress the visibility table for the current camera view 
	// Note that if the vis system needs to be reset, we don't want to use any obsolete data
	// Also, if a sample point hasn't been given, we will skip visibility.
	// Also, if we don't find a vis sector, we'll try to use the last valid one that we had.
	int vis_id = -1;
	VisTableClass * pvs = NULL;
	Vector3 vis_sample_point;
	Compute_Vis_Sample_Point(camera,&vis_sample_point);

	if ((!VisResetNeeded) && VisEnabled) {
		
		vis_id = StaticCullingSystem->Get_Vis_Sector_ID(vis_sample_point);

		if (vis_id == -1) {
			VisSectorMissing = true;
			if (VisSectorFallbackEnabled) {
				vis_id = LastValidVisId;
			}
		} else {

			if ((LastValidVisId != vis_id) && VisSectorDisplayEnabled)  {
				StaticPhysClass * tile = StaticCullingSystem->Find_Vis_Tile(vis_sample_point);
				WWDEBUG_SAY (("Vis Sector: %s\n", tile->Peek_Model ()->Get_Name ()));
			}

			LastValidVisId = vis_id;
			VisSectorMissing = false;
		}
		
		if (vis_id != -1) {
			pvs = VisTableManager.Get_Vis_Table(LastValidVisId);
		}

		if ((VisInverted) && (pvs != NULL)) {
			VisTableClass * new_pvs = NEW_REF(VisTableClass,(*pvs));
			new_pvs->Invert();
			REF_PTR_RELEASE(pvs);
			pvs = new_pvs;
		}
	}

	return pvs;
}


uint32 PhysicsSceneClass::Get_Dynamic_Object_Vis_ID
(
	const AABoxClass & obj_bounds,
	int * node_id
)
{
	return DynamicObjVisSystem->Get_Dynamic_Object_Vis_ID(obj_bounds,node_id);
}

void PhysicsSceneClass::Debug_Display_Dynamic_Vis_Node(int node_id)
{
	if (VisGridDisplayMode == VIS_GRID_DISPLAY_OCCUPIED) {
		AABoxClass bounds;
		DynamicObjVisSystem->Get_Node_Bounds(node_id,&bounds);
		bounds.Extent -= Vector3(5,5,5);
		DEBUG_RENDER_AABOX(bounds,Vector3(0,1,1),0.25f);
	}
}

void PhysicsSceneClass::Lock_Vis_Sample_Point(bool onoff)
{
	VisSamplePointLocked = onoff;
	LockedVisSamplePoint = LastCameraPosition;
}

bool PhysicsSceneClass::Is_Vis_Sample_Point_Locked(void)
{
	return VisSamplePointLocked;
}



/***********************************************************************************************
 * PhysicsSceneClass::Release_Vis_Resources -- Releases resources used by the VIS code         *
 *                                                                                             *
 * INPUT:                                                                                      *
 *                                                                                             *
 * OUTPUT:                                                                                     *
 *                                                                                             *
 * WARNINGS:                                                                                   *
 *                                                                                             *
 * HISTORY:                                                                                    *
 *   7/5/2000   gth : Created.                                                                 *
 *=============================================================================================*/
void PhysicsSceneClass::Release_Vis_Resources(void)
{
	REF_PTR_RELEASE(VisCamera);
}


bool PhysicsSceneClass::VisRenderThreadsPrepared = false;

/***********************************************************************************************
 * PhysicsSceneClass::Reset_Vis -- Sets the internal vis reset flag.                           *
 *                                                                                             *
 * INPUT:                                                                                      *
 *                                                                                             *
 * OUTPUT:                                                                                     *
 *                                                                                             *
 * WARNINGS:                                                                                   *
 *                                                                                             *
 * HISTORY:                                                                                    *
 *   7/5/2000   gth : Created.                                                                 *
 *=============================================================================================*/
void PhysicsSceneClass::Reset_Vis(bool doitnow)
{
	VisRenderThreadsPrepared = false;
	/*
	** defer the actual reset until later.
	** the Update_Vis call and the Save_Map methods will check
	** this bit and do the real reset
	*/
	VisResetNeeded = true;

	if (doitnow) {
		Internal_Vis_Reset();
	}
}


/***********************************************************************************************
 * PhysicsSceneClass::Validate_Vis -- Clears the internal vis reset flag                       *
 *                                                                                             *
 *    This should not normally be called.  It is needed when the level editor loads a level.   *
 *                                                                                             *
 * INPUT:                                                                                      *
 *                                                                                             *
 * OUTPUT:                                                                                     *
 *                                                                                             *
 * WARNINGS:                                                                                   *
 *                                                                                             *
 * HISTORY:                                                                                    *
 *   7/5/2000   gth : Created.                                                                 *
 *=============================================================================================*/
void PhysicsSceneClass::Validate_Vis(void)
{
	/*
	** Clear the reset flag, this is needed after a level is loaded.
	** Normally as static objects are added to the system, the reset
	** flag will be set, but in the case of loading, we are also 
	** loading the visibility data...
	*/
	VisResetNeeded = false;
}


/***********************************************************************************************
 * PhysicsSceneClass::Internal_Vis_Reset -- Resets the vis system if needed                    *
 *                                                                                             *
 * INPUT:                                                                                      *
 *                                                                                             *
 * OUTPUT:                                                                                     *
 *                                                                                             *
 * WARNINGS:                                                                                   *
 *                                                                                             *
 * HISTORY:                                                                                    *
 *   7/5/2000   gth : Created.                                                                 *
 *=============================================================================================*/
void PhysicsSceneClass::Internal_Vis_Reset(void)
{
	if (VisResetNeeded) {

		VisResetNeeded = false;
		WWDEBUG_SAY(("Resetting the visibility system.\r\n"));
		
		/*
		** Throw away all visibility data.
		*/
		VisTableManager.Reset();

		/*
		** Re-partition the static object culling systems for the heck of it.
		** We don't re-partition the dynamic object culling system since it is
		** a massive preprocessing step to actually generate it.
		*/
		StaticCullingSystem->Re_Partition();
		StaticLightingSystem->Re_Partition();

		/*
		** Assign Vis IDs.  Each system may allocate both vis sector ID's and
		** vis object IDs.
		*/
		StaticCullingSystem->Assign_Vis_IDs();
		DynamicObjVisSystem->Assign_Vis_IDs();
		StaticLightingSystem->Assign_Vis_IDs();
		
		/*
		** Force all dynamic objects to recompute their visibility id
		*/
		RefPhysListIterator it(&ObjList);
		while (!it.Is_Done()) {
			DynamicPhysClass * pobj = it.Peek_Obj()->As_DynamicPhysClass();
			if (pobj!=NULL) {
				pobj->Update_Visibility_Status();
			}
			it.Next();
		}
	}
}


/***********************************************************************************************
 * PhysicsSceneClass::Get_Vis_Camera -- returns a pointer (ref-counted) to the vis camera      *
 *                                                                                             *
 *    The VIS camera is allocated the first time it is needed.  Normally this is only done     *
 *    as a pre-processing step inside the level editor.                                        *
 *                                                                                             *
 * INPUT:                                                                                      *
 *                                                                                             *
 * OUTPUT:                                                                                     *
 *                                                                                             *
 * WARNINGS:                                                                                   *
 *                                                                                             *
 * HISTORY:                                                                                    *
 *   7/5/2000   gth : Created.                                                                 *
 *=============================================================================================*/
CameraClass * PhysicsSceneClass::Get_Vis_Camera(void)
{
	if (VisCamera) {
		VisCamera->Add_Ref();
		return VisCamera;
	}

	VisCamera = new CameraClass;
	VisCamera->Set_Clip_Planes(VIS_NEAR_CLIP,VIS_FAR_CLIP);
	VisCamera->Set_View_Plane(DEG_TO_RAD(90.0f),DEG_TO_RAD(90.0f));
	VisCamera->Set_Viewport(Vector2(0,0),Vector2(1,1));
	
	VisCamera->Add_Ref();
	return VisCamera;
}

/***********************************************************************************************
 * PhysicsSceneClass::Update_Vis -- Performs a vis sample from the given coord system          *
 *                                                                                             *
 * INPUT:                                                                                      *
 *                                                                                             *
 * OUTPUT:                                                                                     *
 *                                                                                             *
 * WARNINGS:                                                                                   *
 *                                                                                             *
 * HISTORY:                                                                                    *
 *   7/5/2000   gth : Created.                                                                 *
 *=============================================================================================*/
VisSampleClass
PhysicsSceneClass::Update_Vis
(
	const Matrix3D &	camera_tm,
	VisDirBitsType		direction_bits
)
{
	return Update_Vis(camera_tm.Get_Translation(),camera_tm,direction_bits);
}


/***********************************************************************************************
 * PhysicsSceneClass::Update_Vis -- Performs a vis sample from the given coord system          *
 *                                                                                             *
 * INPUT:                                                                                      *
 *                                                                                             *
 * OUTPUT:                                                                                     *
 *                                                                                             *
 * WARNINGS:                                                                                   *
 *                                                                                             *
 * HISTORY:                                                                                    *
 *   7/5/2000   gth : Created.                                                                 *
 *=============================================================================================*/
VisSampleClass
PhysicsSceneClass::Update_Vis
(
	const Vector3 &	sample_point,
	const Matrix3D &	camera_tm,
	VisDirBitsType		direction_bits,
	CameraClass *		alternate_camera,
	int					user_vis_id
)
{
	/*
	** If the visibility system has been invalidated, reset it now
	*/
	Internal_Vis_Reset();

	/*
	** Look up the vis-sector-id for this vis sample
	*/
	int vis_id = 0;
	if (user_vis_id == -1) {
		vis_id = StaticCullingSystem->Get_Vis_Sector_ID(sample_point);
	} else {
		vis_id = user_vis_id;
	}

	/*
	** Get the existing pvs and make a copy of it that we can 
	** modify with the results of our sampling
	*/
	VisTableClass * original_pvs = VisTableManager.Get_Vis_Table(vis_id,true);

	if (original_pvs == NULL) {
		VisSampleClass vis_sample(camera_tm,direction_bits);
		vis_sample.Init_Error();
		WWDEBUG_SAY(("Vis Sample Rejected - No Vis Sector or Vis Sector ID not assigned!\r\n"));
		return vis_sample;
	}

	VisTableClass * pvs = new VisTableClass(*original_pvs);

	/*
	** Grab the camera, GERD, shader, vertex material...
	*/
	CameraClass * camera = NULL;
	if (alternate_camera) {				// if user is supplying an alternate camera, use it
		camera = alternate_camera;
		camera->Add_Ref();
	} else {									// otherwise use the vis camera
		camera = Get_Vis_Camera();
	}
	WWASSERT (camera != NULL);

	/*
	** Evaluate visiblity for the six views from this point
	*/
	VisSampleClass vis_sample(camera_tm,direction_bits);

	WWDEBUG_SAY(("Generating Vis for sector %d...  ",vis_id));

#if WWPARALLEL_EDITOR_THREADS
	if ((WWParallel::Get_Thread_Count() > 1) && !WWParallel::In_Parallel()) {

		Vis_Render_Directions_Parallel(*camera,*pvs,vis_sample,direction_bits);

	} else
#endif
	{
		VisRenderContextClass context(*camera,*pvs);
		context.Set_Resolution(VIS_RENDER_WIDTH,VIS_RENDER_HEIGHT);
		context.Set_Vis_Quick_And_Dirty(VisQuickAndDirty);

		for (int i=0; i<VIS_DIRECTIONS; i++) {
			if (vis_sample.Direction_Enabled((VisDirType)i)) {
				if (!vis_sample.Sample_Useless() || (direction_bits & VIS_FORCE_ACCEPT)) {
					vis_sample.Set_Cur_Direction((VisDirType)i);
					context.Camera.Set_Transform(vis_sample.Get_Camera_Transform((VisDirType)i));
					Vis_Render_And_Scan(context,vis_sample);
				}
			}
		}
	}

	/*
	** The static culling system needs to propogate the leaf visibility bits through its
	** hierarchy.
	*/
	StaticCullingSystem->Propogate_Hierarchical_Visibility(pvs);

	/*
	** Record how many bits this sample actually changed
	*/
	vis_sample.Set_Bits_Changed(original_pvs->Count_Differences(*pvs));

	/*
	** Accept the sample if it was not rejected -OR- the user has set the VIS_FORCE_ACCEPT bit
	*/
	bool accept_sample = (!vis_sample.Sample_Rejected()) || (direction_bits & VIS_FORCE_ACCEPT);
	if (accept_sample) {
		VisTableManager.Update_Vis_Table(vis_id,pvs);
		WWDEBUG_SAY(("Done! (%d bits changed) \r\n",vis_sample.Get_Bits_Changed()));
	} else {
		WWDEBUG_SAY(("Rejected!\r\n"));
	}

	/*
	** Release assets
	*/
	REF_PTR_RELEASE(camera);
	REF_PTR_RELEASE(original_pvs);
	REF_PTR_RELEASE(pvs);

	return vis_sample;
}


#if WWPARALLEL_EDITOR_THREADS

double VisBenchParallelMs	= 0;
double VisBenchSerialMs		= 0;
double VisBenchSetupMs		= 0;
double VisBenchDirSumMs		= 0;
double VisBenchDirMaxMs		= 0;

static double Vis_Bench_Clock(void)
{
	return (double)std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count() / 1000.0;
}

static bool Prepare_Vis_Model(RenderObjClass * model)
{
	if (model == NULL) {
		return false;
	}

	bool needs_lock = false;
	model->Get_Transform();
	model->Get_Bounding_Box();

	if (	(model->Class_ID() == RenderObjClass::CLASSID_DISTLOD) ||
			(model->Class_ID() == RenderObjClass::CLASSID_COLLECTION)) {
		needs_lock = true;
	}

	if (model->Class_ID() == RenderObjClass::CLASSID_HLOD) {
		HLodClass * hlod = static_cast<HLodClass *>(model);
		if (hlod->Is_Auto_Animating()) {
			needs_lock = true;
		} else if (hlod->Get_HTree() != NULL) {
			hlod->Get_Bone_Transform(0);
		}
	}

	int count = model->Get_Num_Sub_Objects();
	for (int index = 0; index < count; index++) {
		RenderObjClass * sub_object = model->Get_Sub_Object(index);
		if (sub_object != NULL) {
			needs_lock |= Prepare_Vis_Model(sub_object);
			sub_object->Release_Ref();
		}
	}
	return needs_lock;
}

void PhysicsSceneClass::Prepare_Threaded_Static_Casts(void)
{
	Prepare_Vis_Render_Threads();
}

#ifdef PARAM_EDITING_ON

struct SavedVisStateStruct
{
	SavedVisStateStruct(void) : Valid(false), ResetNeeded(false), LastValidVisId(-1) { }

	bool								Valid;
	bool								ResetNeeded;
	int								LastValidVisId;
	std::vector<PhysClass *>	Objects;
	std::vector<int>				ObjectNodes;
	std::vector<int>				ObjectVisIDs;
	std::vector<int>				ObjectSectorIDs;
	std::vector<PhysClass *>	Lights;
	std::vector<int>				LightNodes;
	std::vector<int>				LightSectorIDs;
	DynamicVectorClass<int>		DynamicCellIDs;
};

static SavedVisStateStruct _SavedVisState;

static bool (*_VisBatchStopCheck)(int thread_index) = NULL;
static std::atomic<bool> _VisBatchStopped(false);

void PhysicsSceneClass::Set_Vis_Batch_Stop_Check(bool (*check)(int thread_index))
{
	_VisBatchStopCheck = check;
}

bool PhysicsSceneClass::Was_Vis_Batch_Stopped(void)
{
	return _VisBatchStopped.load();
}

static bool Vis_Batch_Should_Stop(int thread_index)
{
	if (_VisBatchStopped.load(std::memory_order_relaxed)) {
		return true;
	}
	if ((_VisBatchStopCheck != NULL) && _VisBatchStopCheck(thread_index)) {
		_VisBatchStopped = true;
		return true;
	}
	return false;
}

enum
{
	SAVEDVIS_CHUNK_STATIC_OBJECT_TREE = 0x56495301,
	SAVEDVIS_CHUNK_STATIC_LIGHT_TREE,
	SAVEDVIS_CHUNK_VIS_TABLES,
};

static bool Collect_Tree_Links(RefPhysListClass & list,AABTreeCullSystemClass * tree,std::vector<PhysClass *> & objects,std::vector<int> & nodes)
{
	std::unordered_set<AABTreeNodeClass *> visited;
	int listed = 0;
	RefPhysListIterator it(&list);
	for (it.First(); !it.Is_Done(); it.Next()) {
		PhysClass * obj = it.Peek_Obj();
		listed++;
		if (obj->Get_Culling_System() != tree) {
			return false;
		}
		AABTreeNodeClass * node = ((AABTreeLinkClass *)obj->Get_Cull_Link())->Node;
		if (visited.insert(node).second) {
			for (CullableClass * cur = node->Object; cur != NULL; cur = ((AABTreeLinkClass *)cur->Get_Cull_Link())->NextObject) {
				objects.push_back((PhysClass *)cur);
				nodes.push_back((int)node->Index);
			}
		}
	}
	return ((int)objects.size() == listed) && (tree->Object_Count() == listed);
}

void PhysicsSceneClass::Drop_Vis_State(void)
{
	for (size_t i=0; i<_SavedVisState.Objects.size(); i++) {
		_SavedVisState.Objects[i]->Release_Ref();
	}
	for (size_t i=0; i<_SavedVisState.Lights.size(); i++) {
		_SavedVisState.Lights[i]->Release_Ref();
	}
	_SavedVisState = SavedVisStateStruct();
}

bool PhysicsSceneClass::Save_Vis_State(const char * filename)
{
	Drop_Vis_State();
	_SavedVisState.ResetNeeded = VisResetNeeded;
	_SavedVisState.LastValidVisId = LastValidVisId;
	if (VisResetNeeded) {
		_SavedVisState.Valid = true;
		return true;
	}

	if (	!Collect_Tree_Links(StaticObjList,StaticCullingSystem,_SavedVisState.Objects,_SavedVisState.ObjectNodes) ||
			!Collect_Tree_Links(StaticLightList,StaticLightingSystem,_SavedVisState.Lights,_SavedVisState.LightNodes))
	{
		_SavedVisState.Objects.clear();
		_SavedVisState.Lights.clear();
		Drop_Vis_State();
		return false;
	}
	for (size_t i=0; i<_SavedVisState.Objects.size(); i++) {
		PhysClass * obj = _SavedVisState.Objects[i];
		obj->Add_Ref();
		StaticPhysClass * sobj = obj->As_StaticPhysClass();
		_SavedVisState.ObjectVisIDs.push_back(obj->Get_Vis_Object_ID());
		_SavedVisState.ObjectSectorIDs.push_back((sobj != NULL) ? sobj->Get_Vis_Sector_ID() : -1);
	}
	for (size_t i=0; i<_SavedVisState.Lights.size(); i++) {
		PhysClass * obj = _SavedVisState.Lights[i];
		obj->Add_Ref();
		LightPhysClass * light = obj->As_LightPhysClass();
		_SavedVisState.LightSectorIDs.push_back((light != NULL) ? light->Get_Vis_Sector_ID() : -1);
	}
	DynamicVectorClass<AABoxClass> boxes;
	DynamicObjVisSystem->Get_Vis_Cells(_SavedVisState.DynamicCellIDs,boxes);

	RawFileClass file(filename);
	if (!file.Open(RawFileClass::WRITE)) {
		Drop_Vis_State();
		return false;
	}
	{
		ChunkSaveClass csave(&file);
		csave.Begin_Chunk(SAVEDVIS_CHUNK_STATIC_OBJECT_TREE);
		StaticCullingSystem->Save_Static_Data(csave);
		csave.End_Chunk();
		csave.Begin_Chunk(SAVEDVIS_CHUNK_STATIC_LIGHT_TREE);
		StaticLightingSystem->Save_Static_Data(csave);
		csave.End_Chunk();
		csave.Begin_Chunk(SAVEDVIS_CHUNK_VIS_TABLES);
		VisTableManager.Save(csave);
		csave.End_Chunk();
	}
	file.Close();
	_SavedVisState.Valid = true;
	return true;
}

bool PhysicsSceneClass::Restore_Vis_State(const char * filename)
{
	if (!_SavedVisState.Valid) {
		return false;
	}
	VisRenderThreadsPrepared = false;
	if (_SavedVisState.ResetNeeded) {
		Reset_Vis(true);
		Reset_Vis(false);
		Drop_Vis_State();
		return true;
	}

	bool same = (StaticCullingSystem->Object_Count() == (int)_SavedVisState.Objects.size()) &&
					(StaticLightingSystem->Object_Count() == (int)_SavedVisState.Lights.size());
	for (size_t i=0; same && (i<_SavedVisState.Objects.size()); i++) {
		same = (_SavedVisState.Objects[i]->Get_Culling_System() == StaticCullingSystem);
	}
	for (size_t i=0; same && (i<_SavedVisState.Lights.size()); i++) {
		same = (_SavedVisState.Lights[i]->Get_Culling_System() == StaticLightingSystem);
	}
	RawFileClass file(filename);
	if (!same || !file.Open(RawFileClass::READ)) {
		Reset_Vis(true);
		Drop_Vis_State();
		return false;
	}

	for (size_t i=0; i<_SavedVisState.Objects.size(); i++) {
		StaticCullingSystem->Remove_Object(_SavedVisState.Objects[i]);
	}
	for (size_t i=0; i<_SavedVisState.Lights.size(); i++) {
		StaticLightingSystem->Remove_Object(_SavedVisState.Lights[i]->As_LightPhysClass());
	}
	VisTableManager.Reset();
	{
		ChunkLoadClass cload(&file);
		while (cload.Open_Chunk()) {
			switch (cload.Cur_Chunk_ID()) {
				case SAVEDVIS_CHUNK_STATIC_OBJECT_TREE:
					StaticCullingSystem->Load_Static_Data(cload);
					break;
				case SAVEDVIS_CHUNK_STATIC_LIGHT_TREE:
					StaticLightingSystem->Load_Static_Data(cload);
					break;
				case SAVEDVIS_CHUNK_VIS_TABLES:
					VisTableManager.Load(cload);
					break;
			}
			cload.Close_Chunk();
		}
	}
	file.Close();
	for (int i=(int)_SavedVisState.Objects.size()-1; i>=0; i--) {
		PhysClass * obj = _SavedVisState.Objects[i];
		StaticCullingSystem->Add_Object(obj,_SavedVisState.ObjectNodes[i]);
		obj->Set_Vis_Object_ID(_SavedVisState.ObjectVisIDs[i]);
		StaticPhysClass * sobj = obj->As_StaticPhysClass();
		if (sobj != NULL) {
			sobj->Set_Vis_Sector_ID(_SavedVisState.ObjectSectorIDs[i]);
		}
	}
	for (int i=(int)_SavedVisState.Lights.size()-1; i>=0; i--) {
		LightPhysClass * light = _SavedVisState.Lights[i]->As_LightPhysClass();
		StaticLightingSystem->TypedAABTreeCullSystemClass<LightPhysClass>::Add_Object(light,_SavedVisState.LightNodes[i]);
		light->Set_Vis_Sector_ID(_SavedVisState.LightSectorIDs[i]);
	}
	DynamicObjVisSystem->Set_Vis_Cell_IDs(_SavedVisState.DynamicCellIDs);
	LastValidVisId = _SavedVisState.LastValidVisId;
	VisResetNeeded = false;

	RefPhysListIterator it(&ObjList);
	while (!it.Is_Done()) {
		DynamicPhysClass * pobj = it.Peek_Obj()->As_DynamicPhysClass();
		if (pobj != NULL) {
			pobj->Update_Visibility_Status();
		}
		it.Next();
	}
	Drop_Vis_State();
	return true;
}

static void Hash_Vis_Value(unsigned int & hash,int value)
{
	const unsigned char * bytes = (const unsigned char *)&value;
	for (int i=0; i<(int)sizeof(value); i++) {
		hash = (hash ^ bytes[i]) * 16777619u;
	}
}

unsigned int PhysicsSceneClass::Hash_Vis_State(int * table_count,int * true_bits)
{
	unsigned int hash = 2166136261u;
	int tables = 0;
	int bits = 0;
	int count = VisTableManager.Get_Vis_Table_Count();
	Hash_Vis_Value(hash,count);
	for (int sector=0; sector<count; sector++) {
		VisTableClass * table = VisTableManager.Get_Vis_Table(sector);
		Hash_Vis_Value(hash,(table != NULL) ? table->Get_Bit_Count() : -1);
		if (table != NULL) {
			tables++;
			for (int bit=0; bit<table->Get_Bit_Count(); bit++) {
				int on = table->Get_Bit(bit) ? 1 : 0;
				bits += on;
				hash = (hash ^ (unsigned)on) * 16777619u;
			}
			table->Release_Ref();
		}
	}
	RefPhysListIterator it(&StaticObjList);
	for (it.First(); !it.Is_Done(); it.Next()) {
		PhysClass * obj = it.Peek_Obj();
		AABTreeLinkClass * link = (AABTreeLinkClass *)obj->Get_Cull_Link();
		Hash_Vis_Value(hash,(link != NULL && link->Node != NULL) ? (int)link->Node->Index : -1);
		Hash_Vis_Value(hash,obj->Get_Vis_Object_ID());
		StaticPhysClass * sobj = obj->As_StaticPhysClass();
		Hash_Vis_Value(hash,(sobj != NULL) ? sobj->Get_Vis_Sector_ID() : -1);
	}
	RefPhysListIterator lit(&StaticLightList);
	for (lit.First(); !lit.Is_Done(); lit.Next()) {
		PhysClass * obj = lit.Peek_Obj();
		AABTreeLinkClass * link = (AABTreeLinkClass *)obj->Get_Cull_Link();
		Hash_Vis_Value(hash,(link != NULL && link->Node != NULL) ? (int)link->Node->Index : -1);
		LightPhysClass * light = obj->As_LightPhysClass();
		Hash_Vis_Value(hash,(light != NULL) ? light->Get_Vis_Sector_ID() : -1);
	}
	DynamicVectorClass<int> cells;
	DynamicVectorClass<AABoxClass> boxes;
	DynamicObjVisSystem->Get_Vis_Cells(cells,boxes);
	for (int i=0; i<cells.Count(); i++) {
		Hash_Vis_Value(hash,cells[i]);
	}
	if (table_count != NULL) {
		*table_count = tables;
	}
	if (true_bits != NULL) {
		*true_bits = bits;
	}
	return hash;
}

#endif

void PhysicsSceneClass::Prepare_Vis_Render_Threads(void)
{
	if (VisRenderThreadsPrepared) {
		return;
	}
	VisRenderThreadsPrepared = true;

	StaticAABTreeCullClass::Reset_Vis_Render_Locks();
	RefPhysListIterator it(&StaticObjList);
	for (it.First(); !it.Is_Done(); it.Next()) {
		StaticPhysClass * obj = it.Peek_Obj()->As_StaticPhysClass();
		if (obj == NULL) {
			continue;
		}
		obj->Get_Cull_Box();
		if (Prepare_Vis_Model(obj->Peek_Model())) {
			StaticAABTreeCullClass::Add_Vis_Render_Lock(obj);
		}
	}
}


void PhysicsSceneClass::Vis_Render_Directions_Parallel
(
	CameraClass &		camera,
	VisTableClass &	pvs,
	VisSampleClass &	vis_sample,
	VisDirBitsType		direction_bits
)
{
	int directions[VIS_DIRECTIONS];
	int count = 0;
	for (int i=0; i<VIS_DIRECTIONS; i++) {
		if (vis_sample.Direction_Enabled((VisDirType)i)) {
			directions[count++] = i;
		}
	}
	if (count == 0) {
		return;
	}

	double setup_start = Vis_Bench_Clock();
	Prepare_Vis_Render_Threads();

	VisTableClass *	tables[VIS_DIRECTIONS];
	CameraClass *		cameras[VIS_DIRECTIONS];
	VisSampleClass		samples[VIS_DIRECTIONS];
	for (int k=0; k<count; k++) {
		tables[k] = NEW_REF(VisTableClass,(pvs));
		cameras[k] = NEW_REF(CameraClass,(camera));
		samples[k] = vis_sample;
	}

	static VisRasterizerClass * _DirectionRasterizers[VIS_DIRECTIONS] = { NULL };
	for (int k=0; k<count; k++) {
		if (_DirectionRasterizers[k] == NULL) {
			_DirectionRasterizers[k] = new VisRasterizerClass;
		}
	}

	bool quick_and_dirty = VisQuickAndDirty;
	double parallel_start = Vis_Bench_Clock();
	VisBenchSetupMs += parallel_start - setup_start;
	double dir_ms[VIS_DIRECTIONS] = { 0 };
	WWParallel::For(0,count,[&](int k,int thread_index) {
		double dir_start = Vis_Bench_Clock();
		VisDirType dir = (VisDirType)directions[k];
		VisRenderContextClass context(*cameras[k],*tables[k],_DirectionRasterizers[k]);
		context.Set_Resolution(VIS_RENDER_WIDTH,VIS_RENDER_HEIGHT);
		context.Set_Vis_Quick_And_Dirty(quick_and_dirty);
		samples[k].Set_Cur_Direction(dir);
		context.Camera.Set_Transform(samples[k].Get_Camera_Transform(dir));
		Vis_Render_And_Scan(context,samples[k],false);
		dir_ms[k] = Vis_Bench_Clock() - dir_start;
	});
	double serial_start = Vis_Bench_Clock();
	double dir_max = 0;
	for (int k=0; k<count; k++) {
		VisBenchDirSumMs += dir_ms[k];
		dir_max = (dir_ms[k] > dir_max) ? dir_ms[k] : dir_max;
	}
	VisBenchDirMaxMs += dir_max;
	VisBenchParallelMs += serial_start - parallel_start;

	for (int k=0; k<count; k++) {
		if (vis_sample.Sample_Useless() && !(direction_bits & VIS_FORCE_ACCEPT)) {
			break;
		}
		VisDirType dir = (VisDirType)directions[k];
		vis_sample.Set_Cur_Direction(dir);

		if (vis_sample.Sample_Rejected()) {

			VisRenderContextClass context(camera,pvs);
			context.Set_Resolution(VIS_RENDER_WIDTH,VIS_RENDER_HEIGHT);
			context.Set_Vis_Quick_And_Dirty(quick_and_dirty);
			context.Camera.Set_Transform(vis_sample.Get_Camera_Transform(dir));
			Vis_Render_And_Scan(context,vis_sample);
			continue;
		}

		vis_sample.Set_Results((VisStatusType)samples[k].Sample_Status(dir),samples[k].Backface_Fraction(dir));
		pvs.Merge(*tables[k]);

		if (!vis_sample.Sample_Rejected()) {
			VisRenderContextClass context(*cameras[k],pvs,_DirectionRasterizers[k]);
			context.Set_Vis_Quick_And_Dirty(quick_and_dirty);
			DynamicObjVisSystem->Evaluate_Non_Occluder_Visibility(context);
		}
	}

	VisBenchSerialMs += Vis_Bench_Clock() - serial_start;
	for (int k=0; k<count; k++) {
		REF_PTR_RELEASE(tables[k]);
		REF_PTR_RELEASE(cameras[k]);
	}
}

#endif


#if WWPARALLEL_EDITOR_THREADS

double VisBenchBatchMs		= 0;
int VisBenchBatchSectors	= 0;
double VisBenchBatchGroupSumMs	= 0;
double VisBenchBatchGroupMaxMs	= 0;

static std::mutex _VisTableMutex;

void PhysicsSceneClass::Update_Vis_Batch(VisBatchJobStruct * jobs,int count)
{
	if (count <= 0) {
		return;
	}
#ifdef PARAM_EDITING_ON
	_VisBatchStopped = false;
#endif
	if ((WWParallel::Get_Thread_Count() <= 1) || WWParallel::In_Parallel()) {
		for (int i=0; i<count; i++) {
			jobs[i].Result = Update_Vis(jobs[i].SamplePoint,jobs[i].Transform,jobs[i].DirectionBits,jobs[i].Camera,jobs[i].UserVisId);
		}
		return;
	}

	double batch_start = Vis_Bench_Clock();

	static std::vector<VisRasterizerClass *> _BatchRasterizers;
	static std::vector<AABoxRenderObjClass *> _BatchBoxes;
	if (_BatchBoxes.empty()) {
		_BatchBoxes.push_back(NEW_REF(AABoxRenderObjClass,()));
	}
	int first = 0;
	while ((first < count) && !DynamicObjVisSystem->Prepare_Thread_Render_Box(_BatchBoxes[0])) {
		jobs[first].Result = Update_Vis(jobs[first].SamplePoint,jobs[first].Transform,jobs[first].DirectionBits,jobs[first].Camera,jobs[first].UserVisId);
		first++;
	}
	jobs += first;
	count -= first;
	if (count <= 0) {
		VisBenchBatchMs += Vis_Bench_Clock() - batch_start;
		return;
	}

	Internal_Vis_Reset();
	Prepare_Vis_Render_Threads();

	std::vector<int> vis_ids(count);
	std::vector<std::vector<int> > groups;
	std::unordered_map<int,int> group_of;
	for (int i=0; i<count; i++) {
		vis_ids[i] = (jobs[i].UserVisId == -1) ? StaticCullingSystem->Get_Vis_Sector_ID(jobs[i].SamplePoint) : jobs[i].UserVisId;
		std::unordered_map<int,int>::iterator it = group_of.find(vis_ids[i]);
		if (it == group_of.end()) {
			group_of[vis_ids[i]] = (int)groups.size();
			groups.push_back(std::vector<int>(1,i));
		} else {
			groups[it->second].push_back(i);
		}
	}
	VisBenchBatchSectors += (int)groups.size();

	int threads = WWParallel::Get_Thread_Count();
	CameraClass * shared_camera = Get_Vis_Camera();
	std::vector<CameraClass *> cameras(threads,(CameraClass *)NULL);
	for (int t=0; t<threads; t++) {
		cameras[t] = NEW_REF(CameraClass,(*shared_camera));
		if ((int)_BatchRasterizers.size() <= t) {
			_BatchRasterizers.push_back(new VisRasterizerClass);
		}
		if ((int)_BatchBoxes.size() <= t) {
			_BatchBoxes.push_back(NEW_REF(AABoxRenderObjClass,()));
		}
		DynamicObjVisSystem->Prepare_Thread_Render_Box(_BatchBoxes[t]);
	}
	REF_PTR_RELEASE(shared_camera);

	bool quick_and_dirty = VisQuickAndDirty;
	std::vector<int> group_order(groups.size());
	for (size_t g=0; g<groups.size(); g++) {
		group_order[g] = (int)g;
	}
	std::stable_sort(group_order.begin(),group_order.end(),[&](int a,int b) { return groups[a].size() > groups[b].size(); });

	std::vector<double> group_ms(groups.size(),0.0);
	auto group_body = [&](int order_index,int thread_index) {
		int g = group_order[order_index];
		double group_start = Vis_Bench_Clock();
		DynamicAABTreeCullClass::Set_Thread_Render_Box(_BatchBoxes[thread_index]);
		const std::vector<int> & group = groups[g];
		for (size_t n=0; n<group.size(); n++) {
#ifdef PARAM_EDITING_ON
			if (Vis_Batch_Should_Stop(thread_index)) {
				break;
			}
#endif
			VisBatchJobStruct & job = jobs[group[n]];
			CameraClass & camera = (job.Camera != NULL) ? *job.Camera : *cameras[thread_index];
			int vis_id = vis_ids[group[n]];

			VisTableClass * original_pvs = NULL;
			VisTableClass * pvs = NULL;
			{
				std::lock_guard<std::mutex> lock(_VisTableMutex);
				VisTableClass * table = VisTableManager.Get_Vis_Table(vis_id,true);
				if (table != NULL) {
					original_pvs = NEW_REF(VisTableClass,(*table));
					pvs = NEW_REF(VisTableClass,(*table));
					REF_PTR_RELEASE(table);
				}
			}

			VisSampleClass vis_sample(job.Transform,job.DirectionBits);
			if (pvs == NULL) {
				vis_sample.Init_Error();
				job.Result = vis_sample;
				continue;
			}

			VisRenderContextClass context(camera,*pvs,_BatchRasterizers[thread_index]);
			context.Set_Resolution(VIS_RENDER_WIDTH,VIS_RENDER_HEIGHT);
			context.Set_Vis_Quick_And_Dirty(quick_and_dirty);
			for (int i=0; i<VIS_DIRECTIONS; i++) {
				if (vis_sample.Direction_Enabled((VisDirType)i)) {
					if (!vis_sample.Sample_Useless() || (job.DirectionBits & VIS_FORCE_ACCEPT)) {
						vis_sample.Set_Cur_Direction((VisDirType)i);
						context.Camera.Set_Transform(vis_sample.Get_Camera_Transform((VisDirType)i));
						Vis_Render_And_Scan(context,vis_sample);
					}
				}
			}

			StaticCullingSystem->Propogate_Hierarchical_Visibility(pvs);
			vis_sample.Set_Bits_Changed(original_pvs->Count_Differences(*pvs));

			bool accept_sample = (!vis_sample.Sample_Rejected()) || (job.DirectionBits & VIS_FORCE_ACCEPT);
			if (accept_sample) {
				std::lock_guard<std::mutex> lock(_VisTableMutex);
				VisTableManager.Update_Vis_Table(vis_id,pvs);
			}
			job.Result = vis_sample;
			REF_PTR_RELEASE(original_pvs);
			REF_PTR_RELEASE(pvs);
		}
		DynamicAABTreeCullClass::Set_Thread_Render_Box(NULL);
		group_ms[g] = Vis_Bench_Clock() - group_start;
	};
	WWParallel::For(0,(int)groups.size(),group_body);
	double group_max = 0;
	for (size_t g=0; g<group_ms.size(); g++) {
		VisBenchBatchGroupSumMs += group_ms[g];
		group_max = (group_ms[g] > group_max) ? group_ms[g] : group_max;
	}
	VisBenchBatchGroupMaxMs += group_max;

	for (int t=0; t<threads; t++) {
		REF_PTR_RELEASE(cameras[t]);
	}
	VisBenchBatchMs += Vis_Bench_Clock() - batch_start;
}

static int Check_Vis_Point(	PhysicsSceneClass * scene,StaticAABTreeCullClass * static_cull,VisTableMgrClass & tables,
										CameraClass & camera,VisRasterizerClass * rasterizer,int resolution,bool quick_and_dirty,
										PhysicsSceneClass::VisCheckJobStruct & job)
{
	job.MissingIds.Delete_All();
	job.Rejected = false;
	if (job.VisSectorId == -1) {
		return 0;
	}

	VisTableClass * original_pvs = NULL;
	VisTableClass * pvs = NULL;
	{
		std::lock_guard<std::mutex> lock(_VisTableMutex);
		VisTableClass * table = tables.Get_Vis_Table(job.VisSectorId,true);
		if (table != NULL) {
			original_pvs = NEW_REF(VisTableClass,(*table));
			pvs = NEW_REF(VisTableClass,(*table));
			REF_PTR_RELEASE(table);
		}
	}
	if (pvs == NULL) {
		job.VisSectorId = -1;
		return 0;
	}

	VisSampleClass vis_sample(Matrix3D(job.SamplePoint),VIS_ALL);
	VisRenderContextClass context(camera,*pvs,rasterizer);
	context.Set_Resolution(resolution,resolution);
	context.Set_Vis_Quick_And_Dirty(quick_and_dirty);
	for (int i=0; i<VIS_DIRECTIONS; i++) {
		if (!vis_sample.Sample_Useless()) {
			vis_sample.Set_Cur_Direction((VisDirType)i);
			context.Camera.Set_Transform(vis_sample.Get_Camera_Transform((VisDirType)i));
			scene->Check_Vis_Render_And_Scan(context,vis_sample);
		}
	}
	static_cull->Propogate_Hierarchical_Visibility(pvs);
	job.Rejected = vis_sample.Sample_Rejected();

	if (!job.Rejected) {
		int bits = pvs->Get_Bit_Count();
		for (int id=0; id<bits; id++) {
			if ((pvs->Get_Bit(id) != 0) && (original_pvs->Get_Bit(id) == 0)) {
				job.MissingIds.Add(id);
			}
		}
	}
	REF_PTR_RELEASE(original_pvs);
	REF_PTR_RELEASE(pvs);
	return job.MissingIds.Count();
}

void PhysicsSceneClass::Check_Vis_Render_And_Scan(VisRenderContextClass & context,VisSampleClass & vis_sample)
{
	Vis_Render_And_Scan(context,vis_sample);
}

void PhysicsSceneClass::Check_Vis_Batch(VisCheckJobStruct * jobs,int count,int resolution)
{
	if (count <= 0) {
		return;
	}
	if (resolution <= 0) {
		resolution = VIS_RENDER_WIDTH;
	}
	Internal_Vis_Reset();
	bool quick_and_dirty = VisQuickAndDirty;
	for (int i=0; i<count; i++) {
		jobs[i].VisSectorId = StaticCullingSystem->Get_Vis_Sector_ID(jobs[i].SamplePoint);
	}

	static std::vector<VisRasterizerClass *> _CheckRasterizers;
	static std::vector<AABoxRenderObjClass *> _CheckBoxes;
	if (_CheckRasterizers.empty()) {
		_CheckRasterizers.push_back(new VisRasterizerClass);
	}
	if (_CheckBoxes.empty()) {
		_CheckBoxes.push_back(NEW_REF(AABoxRenderObjClass,()));
	}
	int first = 0;
	Prepare_Vis_Render_Threads();
	int threads = WWParallel::Get_Thread_Count();
	CameraClass * shared_camera = Get_Vis_Camera();
	std::vector<CameraClass *> cameras(threads,(CameraClass *)NULL);
	for (int t=0; t<threads; t++) {
		cameras[t] = NEW_REF(CameraClass,(*shared_camera));
		if ((int)_CheckRasterizers.size() <= t) {
			_CheckRasterizers.push_back(new VisRasterizerClass);
		}
		if ((int)_CheckBoxes.size() <= t) {
			_CheckBoxes.push_back(NEW_REF(AABoxRenderObjClass,()));
		}
	}
	REF_PTR_RELEASE(shared_camera);

	while ((first < count) && !DynamicObjVisSystem->Prepare_Thread_Render_Box(_CheckBoxes[0])) {
		std::vector<char> used_box(count,(char)0);
		WWParallel::For(first,count,[&](int index,int thread_index) {
			DynamicAABTreeCullClass::Prepare_Trial_Render_Box(_CheckBoxes[thread_index]);
			DynamicAABTreeCullClass::Set_Thread_Render_Box(_CheckBoxes[thread_index]);
			Check_Vis_Point(this,StaticCullingSystem,VisTableManager,*cameras[thread_index],_CheckRasterizers[thread_index],resolution,quick_and_dirty,jobs[index]);
			DynamicAABTreeCullClass::Set_Thread_Render_Box(NULL);
			used_box[index] = DynamicAABTreeCullClass::Was_Trial_Box_Rendered(_CheckBoxes[thread_index]) ? 1 : 0;
		});
		while ((first < count) && (used_box[first] == 0)) {
			first++;
		}
		if (first < count) {
			CameraClass * camera = Get_Vis_Camera();
			Check_Vis_Point(this,StaticCullingSystem,VisTableManager,*camera,_CheckRasterizers[0],resolution,quick_and_dirty,jobs[first]);
			REF_PTR_RELEASE(camera);
			first++;
		}
	}
	for (int t=0; t<threads; t++) {
		DynamicObjVisSystem->Prepare_Thread_Render_Box(_CheckBoxes[t]);
	}

	WWParallel::For(first,count,[&](int index,int thread_index) {
		DynamicAABTreeCullClass::Set_Thread_Render_Box(_CheckBoxes[thread_index]);
		Check_Vis_Point(this,StaticCullingSystem,VisTableManager,*cameras[thread_index],_CheckRasterizers[thread_index],resolution,quick_and_dirty,jobs[index]);
		DynamicAABTreeCullClass::Set_Thread_Render_Box(NULL);
	});

	for (int t=0; t<threads; t++) {
		REF_PTR_RELEASE(cameras[t]);
	}
}

void PhysicsSceneClass::Get_Dynamic_Vis_Cells(DynamicVectorClass<int> & vis_ids,DynamicVectorClass<AABoxClass> & boxes)
{
	DynamicObjVisSystem->Get_Vis_Cells(vis_ids,boxes);
}

#else

void PhysicsSceneClass::Update_Vis_Batch(VisBatchJobStruct * jobs,int count)
{
	for (int i=0; i<count; i++) {
		jobs[i].Result = Update_Vis(jobs[i].SamplePoint,jobs[i].Transform,jobs[i].DirectionBits,jobs[i].Camera,jobs[i].UserVisId);
	}
}

#endif


/***********************************************************************************************
 * PhysicsSceneClass::Get_Static_Light_Count -- returns the number of static lights            *
 *                                                                                             *
 *    Each static light allocates a PVS.  This accessor will let you loop over each light      *
 *    and update its PVS.                                                                      *
 *                                                                                             *
 * INPUT:                                                                                      *
 *                                                                                             *
 * OUTPUT:                                                                                     *
 *                                                                                             *
 * WARNINGS:                                                                                   *
 *                                                                                             *
 * HISTORY:                                                                                    *
 *   7/19/2000  gth : Created.                                                                 *
 *=============================================================================================*/
int PhysicsSceneClass::Get_Static_Light_Count(void)
{
	/*
	** Count the lights in the list
	*/
	int counter = 0;
	RefPhysListIterator light_it = Get_Static_Light_Iterator();
	for (light_it.First();!light_it.Is_Done(); light_it.Next()) {
		counter++;
	}
	
	return counter;
}


/***********************************************************************************************
 * PhysicsSceneClass::Generate_Vis_For_Light -- generate a PVS for the specified light         *
 *                                                                                             *
 * INPUT:                                                                                      *
 *                                                                                             *
 * OUTPUT:                                                                                     *
 *                                                                                             *
 * WARNINGS:                                                                                   *
 *                                                                                             *
 * HISTORY:                                                                                    *
 *   7/19/2000  gth : Created.                                                                 *
 *=============================================================================================*/
void PhysicsSceneClass::Generate_Vis_For_Light(int light_index)
{
	/*
	** For lights, we're going to use the VIS camera but we're going to tweak the far
	** clip plane to be the outer-radius of the light's falloff sphere.
	*/
	CameraClass * camera = Get_Vis_Camera();

	/*
	** Find the specified light. Array-like access into a list...
	*/
	RefPhysListIterator light_it = Get_Static_Light_Iterator();
	for (; light_index > 0; light_index--) {
		light_it.Next(); 
	}
	
	/*
	** Update vis for the specified light.
	*/
	LightPhysClass * light = light_it.Peek_Obj()->As_LightPhysClass();
	if (	(light != NULL) && 
			(light->Get_Vis_Sector_ID() != 0xFFFFFFFF) &&
			(light->Peek_Model() != NULL) &&
			(light->Peek_Model()->Class_ID() == RenderObjClass::CLASSID_LIGHT)) 
	{
		/*
		** Perform the vis sample
		*/
		LightClass * lightmodel = (LightClass *)light->Peek_Model();
		camera->Set_Clip_Planes(0.01f,lightmodel->Get_Attenuation_Range());
		camera->Set_Transform(light->Get_Transform());

		Update_Vis(	light->Get_Transform().Get_Translation(),
						light->Get_Transform(),
						(VisDirBitsType)(VIS_ALL | VIS_FORCE_ACCEPT),
						camera,
						light->Get_Vis_Sector_ID()	);

	}

	/*
	** Done, reset the camera clip planes, release resources
	*/
	camera->Set_Clip_Planes(VIS_NEAR_CLIP,VIS_FAR_CLIP);
	REF_PTR_RELEASE(camera);
}


/***********************************************************************************************
 * PhysicsSceneClass::Generate_Vis_For_Lights -- Generate_Vis_For_Light for a range of lights  *
 *                                                                                             *
 *    Editor builds with threads sample the lights through Update_Vis_Batch, each light with   *
 *    its own copy of the vis camera set up the way Generate_Vis_For_Light sets it.            *
 *=============================================================================================*/
void PhysicsSceneClass::Generate_Vis_For_Lights(int first_light,int last_light)
{
#if WWPARALLEL_EDITOR_THREADS
	if ((WWParallel::Get_Thread_Count() > 1) && !WWParallel::In_Parallel()) {
		CameraClass * vis_camera = Get_Vis_Camera();
		std::vector<VisBatchJobStruct> jobs;
		int index = 0;
		RefPhysListIterator light_it = Get_Static_Light_Iterator();
		for (light_it.First(); !light_it.Is_Done() && (index < last_light); light_it.Next(), index++) {
			if (index < first_light) {
				continue;
			}
			LightPhysClass * light = light_it.Peek_Obj()->As_LightPhysClass();
			if (	(light != NULL) && 
					(light->Get_Vis_Sector_ID() != 0xFFFFFFFF) &&
					(light->Peek_Model() != NULL) &&
					(light->Peek_Model()->Class_ID() == RenderObjClass::CLASSID_LIGHT)) 
			{
				LightClass * lightmodel = (LightClass *)light->Peek_Model();
				CameraClass * camera = NEW_REF(CameraClass,(*vis_camera));
				camera->Set_Clip_Planes(0.01f,lightmodel->Get_Attenuation_Range());
				camera->Set_Transform(light->Get_Transform());

				VisBatchJobStruct job;
				job.SamplePoint = light->Get_Transform().Get_Translation();
				job.Transform = light->Get_Transform();
				job.DirectionBits = (VisDirBitsType)(VIS_ALL | VIS_FORCE_ACCEPT);
				job.Camera = camera;
				job.UserVisId = light->Get_Vis_Sector_ID();
				jobs.push_back(job);
			}
		}
		if (!jobs.empty()) {
			Update_Vis_Batch(&jobs[0],(int)jobs.size());
		}
		for (size_t i=0; i<jobs.size(); i++) {
			REF_PTR_RELEASE(jobs[i].Camera);
		}
		REF_PTR_RELEASE(vis_camera);
		return;
	}
#endif
	for (int i=first_light; i<last_light; i++) {
		Generate_Vis_For_Light(i);
	}
}


/***********************************************************************************************
 * PhysicsSceneClass::Vis_Render_And_Scan -- Renders the scene and scans for visible objects   *
 *                                                                                             *
 * INPUT:                                                                                      *
 *                                                                                             *
 * OUTPUT:                                                                                     *
 *                                                                                             *
 * WARNINGS:                                                                                   *
 *                                                                                             *
 * HISTORY:                                                                                    *
 *   7/5/2000   gth : Created.                                                                 *
 *=============================================================================================*/
void PhysicsSceneClass::Vis_Render_And_Scan(VisRenderContextClass & context,VisSampleClass & vis_sample,bool include_dynamic)
{
	/*
	** Have the static culling system evaluate visibility for the occluders
	** and build the z-buffer in the process.
	*/
	WWASSERT(context.VisRasterizer != NULL);
	context.VisRasterizer->Set_Render_Mode(IDBufferClass::OCCLUDER_MODE);
	StaticCullingSystem->Evaluate_Occluder_Visibility(context,vis_sample);
	
	if (!WWParallel::In_Parallel() || !DynamicAABTreeCullClass::Has_Thread_Render_Box()) {
		if (!WWParallel::In_Worker()) {
			On_Vis_Occluders_Rendered(context,vis_sample);
		}
	}

	/*
	** Evaluate the visibility of the non-occluders in all systems
	*/
	if (!vis_sample.Sample_Rejected()) {
		context.VisRasterizer->Set_Render_Mode(IDBufferClass::NON_OCCLUDER_MODE);
		StaticCullingSystem->Evaluate_Non_Occluder_Visibility(context,vis_sample);
		if (include_dynamic) {
			DynamicObjVisSystem->Evaluate_Non_Occluder_Visibility(context);
		}
	}

}


/***********************************************************************************************
 * PhysicsSceneClass::Generate_Vis_Statistics_Report -- Stats about the visibility in the leve *
 *                                                                                             *
 * INPUT:                                                                                      *
 *                                                                                             *
 * OUTPUT:                                                                                     *
 *                                                                                             *
 * WARNINGS:                                                                                   *
 *                                                                                             *
 * HISTORY:                                                                                    *
 *   7/5/2000   gth : Created.                                                                 *
 *=============================================================================================*/
void PhysicsSceneClass::Generate_Vis_Statistics_Report(DynamicVectorClass<VisSectorStatsClass> & report)
{
	/*
	** Loop over each of the vis sectors in the level, adding up how many polygons and 
	** and how much texture memory can be seen from each one.
	*/
	VisSectorStatsClass stats;
	RefPhysListIterator it(&StaticObjList);

	for (it.First(); !it.Is_Done(); it.Next()) {
		StaticPhysClass * obj = it.Peek_Obj()->As_StaticPhysClass();
		if (obj && obj->Is_Vis_Sector()) {
			VisTableClass * vistbl = VisTableManager.Get_Vis_Table(obj->Get_Vis_Sector_ID());
			stats.Compute_Stats(obj,vistbl);
			report.Add(stats);
			REF_PTR_RELEASE(vistbl);
		}
	}
}


/***********************************************************************************************
 * PhysicsSceneClass::Optimize_Visibility_Data -- combines and removes redundant vis data      *
 *                                                                                             *
 *    This function does three things.                                                         *
 *    - The dynamic object AABTree removes useless leaf nodes (nodes with visibility identical *
 *      to their parent)                                                                       *
 *    - All vis "objects" are checked and combined if their visibility is nearly the same      *
 *    - All vis "sectors" are checked and combined if their visibility is nearly the same      *
 *                                                                                             *
 * INPUT:                                                                                      *
 * progress_status - class the the physics scene will update as the process proceeds.          *
 *                                                                                             *
 * OUTPUT:                                                                                     *
 *                                                                                             *
 * WARNINGS:                                                                                   *
 *                                                                                             *
 * HISTORY:                                                                                    *
 *   7/5/2000   gth : Created.                                                                 *
 *=============================================================================================*/
void PhysicsSceneClass::Optimize_Visibility_Data(VisOptProgressClass & stats)
{

	/*
	** Initialize the progress_status.
	** I'm goint to count one operation per each of the following
	** - each node in the dynamic aabtree for the "Prune_Redundant_Leaf_Nodes" process
	** - each vis object for the "Combine_Redundant_Vis_Objects" process
	** - each vis sector for the "Combine_Redundant_Vis_Sectors" process
	*/
	stats.Reset(DynamicObjVisSystem->Partition_Node_Count() + Get_Vis_Table_Size() + Get_Vis_Table_Count());
	stats.Set_Initial_Bit_Count(VisTableManager.Get_Vis_Table_Size() * VisTableManager.Get_Vis_Table_Count());
	stats.Set_Initial_Sector_Count(Get_Vis_Table_Count());
	stats.Set_Initial_Object_Count(Get_Vis_Table_Size());
	stats.Set_Initial_Dynamic_Cell_Count(DynamicObjVisSystem->Partition_Node_Count());

	/*
	** Create a VisOptimizationContextClass and optimize the vis data
	*/
	VisOptimizationContextClass optcontext(this,stats);
	optcontext.Optimize(&VisTableManager,DynamicObjVisSystem);

	/*
	** Reset all of dynamic objects' cached vis-ID and cull node.
	*/
	RefPhysListIterator it(&ObjList);

	for (it.First(); !it.Is_Done(); it.Next()) {
		DynamicPhysClass * obj = it.Peek_Obj()->As_DynamicPhysClass();
		if (obj != NULL) {
			obj->Update_Visibility_Status();
		}
	}

	/*
	** Finish the statistics
	*/
	stats.Set_Final_Bit_Count(VisTableManager.Get_Vis_Table_Size() * VisTableManager.Get_Vis_Table_Count());
	stats.Set_Final_Sector_Count(Get_Vis_Table_Count());
	stats.Set_Final_Object_Count(Get_Vis_Table_Size());
	stats.Set_Final_Dynamic_Cell_Count(DynamicObjVisSystem->Partition_Node_Count());
}


/***********************************************************************************************
 * PhysicsSceneClass::Merge_Vis_Sector_IDs -- Merges two sector ID's                           *
 *                                                                                             *
 *    The greater ID will be set equal to the lesser ID.  This should only be called by the    *
 *    vis optimization process and relies on a VisOptimizationContext to track the changes     *
 *    to the actual VIS bit vectors.                                                           *
 *                                                                                             *
 * INPUT:                                                                                      *
 *                                                                                             *
 * OUTPUT:                                                                                     *
 *                                                                                             *
 * WARNINGS:                                                                                   *
 *                                                                                             *
 * HISTORY:                                                                                    *
 *   7/5/2000   gth : Created.                                                                 *
 *=============================================================================================*/
void PhysicsSceneClass::Merge_Vis_Sector_IDs(uint32 id0,uint32 id1)
{
	StaticCullingSystem->Merge_Vis_Sector_IDs(id0,id1);
	StaticLightingSystem->Merge_Vis_Sector_IDs(id0,id1);
}


/***********************************************************************************************
 * PhysicsSceneClass::Merge_Vis_Object_IDs -- combines two vis object ID's                     *
 *                                                                                             *
 *    The greater ID will be set equal to the lesser ID.  This should only be called by the    *
 *    vis optimization process and relies on a VisOptimizationContext to track the changes     *
 *    to the actual VIS bit vectors.                                                           *
 *                                                                                             *
 * INPUT:                                                                                      *
 *                                                                                             *
 * OUTPUT:                                                                                     *
 *                                                                                             *
 * WARNINGS:                                                                                   *
 *                                                                                             *
 * HISTORY:                                                                                    *
 *   7/5/2000   gth : Created.                                                                 *
 *=============================================================================================*/
void PhysicsSceneClass::Merge_Vis_Object_IDs(uint32 id0,uint32 id1)
{
	StaticCullingSystem->Merge_Vis_Object_IDs(id0,id1);
	DynamicObjVisSystem->Merge_Vis_Object_IDs(id0,id1);
}
