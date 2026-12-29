"""Erzeugt minimale .tbd-Stubs (nur Symbolnamen) fuer das Cross-Linken ohne Xcode-SDK."""
import re,sys,os
root=os.path.dirname(os.path.abspath(__file__)); shim=os.path.join(root,'..','shim')
def syms(f): 
    t=open(os.path.join(shim,f)).read()
    return sorted(set(re.findall(r'\b(CF[A-Z]\w+|CG[A-Z]\w+) \((?!\))',t.split('#ifdef __APPLE__')[0])))
def tbd(path,install,names):
    os.makedirs(os.path.dirname(path),exist_ok=True)
    open(path,'w').write("--- !tapi-tbd\ntbd-version: 4\ntargets: [ arm64-macos, x86_64-macos ]\ninstall-name: '%s'\nexports:\n  - targets: [ arm64-macos, x86_64-macos ]\n    symbols: [ %s ]\n...\n"%(install,', '.join('_'+n for n in names)))
F='/System/Library/Frameworks/%s.framework/Versions/%s/%s'
def fw(n,v,s): tbd(f'{root}/{n}.framework/{n}.tbd',F%(n,v,n),s)
fw('CoreFoundation','A',[s for s in syms('CoreFoundation/CoreFoundation.h') if s not in('CFRangeMake','CFSTR')]+['kCFAllocatorDefault','kCFAllocatorNull','kCFTypeDictionaryKeyCallBacks','kCFTypeDictionaryValueCallBacks','kCFTypeArrayCallBacks','__CFConstantStringClassReference'])
fw('CoreGraphics','A',[s for s in syms('CoreGraphics/CoreGraphics.h') if s!='CGRectMake'])
fw('AppKit','C',['NSApp'])
tbd(f'{root}/libobjc.tbd','/usr/lib/libobjc.A.dylib',"objc_msgSend objc_msgSendSuper class_getName objc_getClass objc_getProtocol objc_allocateClassPair objc_registerClassPair class_addIvar class_addMethod class_addProtocol sel_registerName object_getInstanceVariable object_setInstanceVariable".split())

if 'libsystem' in sys.argv:
    import ziglang
    t=open(os.path.join(os.path.dirname(ziglang.__file__),'lib/libc/darwin/libSystem.tbd')).read()
    t=re.sub(r"targets:(\s*)\[[^\]]*\]",r"targets:\1[ arm64-macos, x86_64-macos ]",t)
    open(f'{root}/libSystem.tbd','w').write(t)
