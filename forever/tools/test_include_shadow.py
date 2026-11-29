"""Guard: no file in a PUBLIC include dir may shadow a C++ standard header (case-insensitive)."""
import os, sys
STD = {'version','config','algorithm','array','atomic','chrono','filesystem','format','functional','map','memory','mutex','optional','string','thread','utility','vector','set','list','queue','span','ranges','concepts','compare','coroutine','exception','fstream','future','initializer_list','iostream','iterator','limits','locale','new','numbers','numeric','random','ratio','regex','scoped_allocator','sstream','stdexcept','stop_token','streambuf','system_error','tuple','type_traits','typeindex','typeinfo','unordered_map','unordered_set','valarray','variant','barrier','bit','bitset','latch','semaphore','shared_mutex','source_location','stack','cassert','cctype','cerrno','cfloat','cinttypes','climits','cmath','csetjmp','csignal','cstdarg','cstddef','cstdint','cstdio','cstdlib','cstring','ctime','cuchar','cwchar','cwctype','deque','forward_list'}
# root + PUBLIC include dirs per CMakeLists.txt (forever/src + root)
DIRS = ['.', 'forever/src']
fails = []
for d in DIRS:
    if not os.path.isdir(d): continue
    for f in os.listdir(d):
        if os.path.isfile(os.path.join(d, f)):
            base = f.lower().rsplit('.', 1)[0]
            if base in STD and f != 'VERSION.txt':
                fails.append(os.path.join(d, f))
# VERSION.txt itself: allowed only because .txt is not includable as <version>... except Windows ignores case AND extension is part of the name: <version> never matches VERSION.txt. Verify:
assert not any(x.lower().endswith('version') and '.' not in os.path.basename(x) for x in fails), fails
if fails:
    print('SHADOWING FILES:', fails); sys.exit(1)
print('no shadowing headers in PUBLIC include dirs: OK')
