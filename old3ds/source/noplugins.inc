// This version has no plugins. What is here stands in for the little that files shared with the usual version ask of them.

#define barRoom() 0 // the status bar
#define drawPlugins NULL
#define pluginsTotal NULL
#define pressPluginsCell NULL
#define closePlugins NULL
#define addGroundMarks(id, name, limit) ((void)0)

// What an item is called in a list of what can be done with it.
static const char* itemListName(const ObjDef* d) {
	return !d ? "Item" : d->name ? d->name : "";
}
