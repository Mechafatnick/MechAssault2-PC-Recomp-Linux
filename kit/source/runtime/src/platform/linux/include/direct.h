/* <direct.h> on Linux. */
#include <unistd.h>
#include <sys/stat.h>
#define _mkdir(p) mkdir((p), 0755)
#define _getcwd getcwd
#define _chdir chdir
#define _rmdir rmdir
