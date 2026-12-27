// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.

#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_MESH_COMMANDS_H
#define __EDITOR_MESH_COMMANDS_H

#include <string>
#include <vector>

bool	EditorMesh_Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled);

bool	EditorMesh_Run_Line (const char *line, std::string &result, std::string &error);

void	EditorMesh_Begin_Batch (void);
bool	EditorMesh_End_Batch (bool apply, std::string &error);

bool			EditorMesh_Is_Open (void);
std::string	EditorMesh_File (void);
std::string	EditorMesh_Model_Name (void);
bool			EditorMesh_Can_Undo (void);
bool			EditorMesh_Can_Redo (void);
bool			EditorMesh_Is_Modified (void);

bool			EditorMesh_Save_Replaces (const std::string &file, const std::string &rename);

class NodeClass;
namespace MeshEdit { class ModelClass; }
std::string	EditorMesh_Terrain_File (NodeClass *terrain);
bool			EditorMesh_Read_Terrain (NodeClass *terrain, MeshEdit::ModelClass &model, std::string &path, std::string &error);
bool			EditorMesh_Texture_Exists (const std::string &name);

#define EDITOR_MESH_FIRST_ID		34523
class CCmdUI;
void	EditorMesh_Ensure_Menu (void);
bool	EditorMesh_On_Command (unsigned int id);
bool	EditorMesh_On_Update_Command (CCmdUI *cmd_ui);

const char *	EditorMesh_Help_Text (void);

#endif
