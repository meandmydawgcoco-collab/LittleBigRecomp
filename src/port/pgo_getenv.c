/* The profile library wants a plain getenv; boot_main.cpp has taken the place of
 * the imported one, and the C runtime's own would bring that in a second time. */
#ifdef LBP_PGO_GEN
extern char* (*__imp_getenv)(const char*);
char* getenv(const char* name) { return __imp_getenv(name); }
#endif
