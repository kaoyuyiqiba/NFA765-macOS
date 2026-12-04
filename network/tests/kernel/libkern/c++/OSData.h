#pragma once
#include <IOKit/IOWorkLoop.h>
#include <stdlib.h>
#include <string.h>
class OSData : public OSObject {
 void *data=nullptr;
public:
 static OSData *withBytes(const void *p,unsigned n) {
  auto d=new OSData; d->data=malloc(n); memcpy(d->data,p,n); return d;
 }
 const void *getBytesNoCopy() { return data; }
 ~OSData() { free(data); }
};
