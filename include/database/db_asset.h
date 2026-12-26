// Asset lookups used by the Store text code. The union is returned in RAX.
#pragma once

struct Font_s;
struct Material;
struct LocalizeEntry
{
	const char *value;
	const char *name;
};

enum XAssetType
{
	ASSET_TYPE_MATERIAL = 0x05,
	ASSET_TYPE_FONT = 0x18,
	ASSET_TYPE_LOCALIZE_ENTRY = 0x1B,
};

union XAssetHeader
{
	Font_s *font;
	Material *material;
	LocalizeEntry *localize;
};

XAssetHeader DB_FindXAssetHeader(XAssetType type, const char *name, int allowCreateDefault);
