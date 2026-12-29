/* Fresh native-rebuild target.  It compiles the clean ARM64 implementation
   as a separate executable, retaining only the independently verified Dell
   wire protocol and ICA callback contract; it never loads the Intel bundle. */
#define DELL_REWRITE_CANDIDATE 1
#include "../DellICAScanner/main.c"
