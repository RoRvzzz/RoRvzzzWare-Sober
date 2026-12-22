#pragma once

static_assert(offsetof(GCheader, marked) == 0x0);
static_assert(offsetof(GCheader, tt) == 0x1);
static_assert(offsetof(GCheader, memcat) == 0x2);
static_assert(offsetof(TValue, tt) == 0xC);
static_assert(sizeof(TValue) == 0x10);

static_assert(offsetof(lua_State, singlestep) == 0x6);
static_assert(offsetof(lua_State, stacksize) == 0x10);
static_assert(offsetof(lua_State, size_ci) == 0x14);
static_assert(offsetof(lua_State, end_ci) == 0x18);
static_assert(offsetof(lua_State, base_ci) == 0x20);
static_assert(offsetof(lua_State, namecall) == 0x28);
static_assert(offsetof(lua_State, nCcalls) == 0x30);
static_assert(offsetof(lua_State, finalizers) == 0x38);
static_assert(offsetof(lua_State, openupval) == 0x40);
static_assert(offsetof(lua_State, userdata) == 0x48);
static_assert(offsetof(lua_State, gt) == 0x50);
static_assert(offsetof(lua_State, ci) == 0x58);
static_assert(offsetof(lua_State, stack_last) == 0x60);
static_assert(offsetof(lua_State, global) == 0x68);
static_assert(offsetof(lua_State, stack) == 0x70);
static_assert(offsetof(lua_State, base) == 0x78);
static_assert(offsetof(lua_State, top) == 0x80);
static_assert(sizeof(lua_State) == 0x88);

static_assert(offsetof(CallInfo, func) == 0x8);
static_assert(offsetof(CallInfo, base) == 0x10);
static_assert(offsetof(CallInfo, top) == 0x18);
static_assert(offsetof(CallInfo, savedpc) == 0x20);
static_assert(sizeof(CallInfo) == 0x30);

static_assert(offsetof(stringtable, hashshift) == 0x8);
static_assert(offsetof(stringtable, hash) == 0x10);
static_assert(offsetof(stringtable, nuse) == 0x18);
static_assert(offsetof(stringtable, size) == 0x1C);

static_assert(offsetof(TString, lowBits) == 0x4);
static_assert(offsetof(TString, atom) == 0x6);
static_assert(offsetof(TString, next) == 0x8);
static_assert(offsetof(TString, hash) == 0x10);
static_assert(offsetof(TString, len) == 0x14);
static_assert(offsetof(TString, data) == 0x18);

static_assert(offsetof(Udata, metatable) == 0x8);
static_assert(offsetof(Udata, data) == 0x10);

static_assert(offsetof(UpVal, v) == 0x8);
static_assert(sizeof(UpVal) == 0x28);

static_assert(offsetof(Closure, nupvalues) == 0x4);
static_assert(offsetof(Closure, isC) == 0x6);
static_assert(offsetof(Closure, env) == 0x10);
static_assert(offsetof(Closure, c.f) == 0x28);
static_assert(offsetof(Closure, c.upvals) == 0x30);
static_assert(offsetof(Closure, l.p) == 0x18);
static_assert(offsetof(Closure, l.uprefs) == 0x20);

static_assert(offsetof(LuaTable, lsizenode) == 0x4);
static_assert(offsetof(LuaTable, readonly) == 0x5);
static_assert(offsetof(LuaTable, safeenv) == 0x6);
static_assert(offsetof(LuaTable, metatable) == 0x10);
static_assert(offsetof(LuaTable, array) == 0x20);
static_assert(offsetof(LuaTable, node) == 0x28);
static_assert(sizeof(LuaTable) == 0x30);

static_assert(offsetof(Proto, p) == 0x10);
static_assert(offsetof(Proto, debuginsn) == 0x30);
static_assert(offsetof(Proto, source) == 0x40);
static_assert(offsetof(Proto, locvars) == 0x48);
static_assert(offsetof(Proto, upvalues) == 0x50);
static_assert(offsetof(Proto, execdata) == 0x60);
static_assert(offsetof(Proto, k) == 0x70);
static_assert(offsetof(Proto, code) == 0x78);
static_assert(offsetof(Proto, lineinfo) == 0x88);
static_assert(offsetof(Proto, typeinfo) == 0x90);
static_assert(offsetof(Proto, sizelineinfo) == 0xA0);
static_assert(offsetof(Proto, sizecode) == 0xAC);
static_assert(offsetof(Proto, sizep) == 0xB4);
static_assert(offsetof(Proto, sizek) == 0xB8);
static_assert(offsetof(Proto, sizeupvalues) == 0xBC);
static_assert(offsetof(Proto, feedbackvec) == 0xC0);
static_assert(offsetof(Proto, lazychunk) == 0xE8);
static_assert(sizeof(Proto) == 0xF0);

static_assert(offsetof(global_State, strt) == 0x0);
static_assert(offsetof(global_State, frealloc) == 0x20);
static_assert(offsetof(global_State, totalbytes) == 0x38);
static_assert(offsetof(global_State, grayagain) == 0x50);
static_assert(offsetof(global_State, currentwhite) == 0x58);
static_assert(offsetof(global_State, gcstate) == 0x5A);
static_assert(offsetof(global_State, gcstepsize) == 0x64);
static_assert(offsetof(global_State, freepages) == 0x68);
static_assert(offsetof(global_State, allgcopages) == 0x1A8);
static_assert(offsetof(global_State, freegcopages) == 0x1B0);
static_assert(offsetof(global_State, mainthread) == 0x2F0);
static_assert(offsetof(global_State, sweepgcopage) == 0x300);
static_assert(offsetof(global_State, uvhead) == 0x308);
static_assert(offsetof(global_State, mt) == 0x330);
static_assert(offsetof(global_State, tmname) == 0x398);
static_assert(offsetof(global_State, ttname) == 0x440);
static_assert(offsetof(global_State, cagealloc) == 0x4A8);
static_assert(offsetof(global_State, sweepgcopage_cage) == 0x5F8);
static_assert(offsetof(global_State, cageud) == 0x600);
static_assert(offsetof(global_State, registry) == 0x618);
static_assert(offsetof(global_State, cb) == 0x630);
static_assert(offsetof(global_State, cb.userthread) == 0x658);
static_assert(offsetof(global_State, cb.useratom) == 0x660);
static_assert(offsetof(global_State, cb.onallocate) == 0x668);
static_assert(offsetof(global_State, cb.onfree) == 0x678);
static_assert(offsetof(global_State, cb.interrupt) == 0x688);
static_assert(offsetof(global_State, cb.preresume) == 0x690);
static_assert(offsetof(global_State, ptrenckey) == 0x6A0);
static_assert(offsetof(global_State, rngstate) == 0x6C0);
static_assert(offsetof(global_State, ecb.destroy) == 0x6E0);
static_assert(offsetof(global_State, ecbdata) == 0x730);
static_assert(offsetof(global_State, taggedpageset) == 0x2DC0);
static_assert(offsetof(global_State, sweeppageset) == 0x3840);
static_assert(offsetof(global_State, memcatbytes) == 0x3848);
static_assert(offsetof(global_State, udatamt) == 0x4848);
static_assert(offsetof(global_State, weakregistry) == 0x4C48);
static_assert(offsetof(global_State, gcstats) == 0x54D0);
static_assert(offsetof(global_State, lastprotoid) == 0x5588);
