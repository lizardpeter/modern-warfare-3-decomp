// universal/com_stringtable.h: the .csv tables of the fast files.
#pragma once

struct StringTable;

void StringTable_GetAsset(const char *filename, const StringTable **table);
int StringTable_GetRowCount(const StringTable *table);
// "" outside the table
const char *StringTable_GetColumnValueForRow(const StringTable *table, int row, int column);
// the value's cell in the first row whose comparisonColumn is `value`
const char *StringTable_Lookup(const StringTable *table, int comparisonColumn, const char *value, int valueColumn);
