// gfx_d3d/r_material.cpp: material lookups for the 2D command stream.
#include "gfx_d3d/r_rendercmds_2d.h"
#include "database/db_asset.h"

// 82754398  gfx_d3d/r_material.cpp:1097  Store 1401E6730
bool Material_IsDefault(const Material *material)
{
	return material->textureTable == data_144431AD8->textureTable &&
	       material->constantTable == data_144431AD8->constantTable &&
	       material->techniqueSet == data_144431AD8->techniqueSet;
}

// 82754488  gfx_d3d/r_material.cpp:1244  Store 1401E68A0
Material *Material_RegisterHandle(const char *name, int)
{
	if (!*name)
		return data_144431AD8;
	return DB_FindXAssetHeader(ASSET_TYPE_MATERIAL, name, 1).material;
}
