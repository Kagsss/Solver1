import sys
h=open(sys.argv[1],encoding='utf-8').read()
assert ')PAGEHTML"' not in h and '/*NATIVE_INFO*/null' in h
open(sys.argv[2],'w',encoding='utf-8').write('const char* PAGE_HTML = R"PAGEHTML('+h+')PAGEHTML";\n')
