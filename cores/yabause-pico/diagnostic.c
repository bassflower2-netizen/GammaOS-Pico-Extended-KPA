/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "diagnostic.h"
#include <string.h>
static void *context;
static void (*publish)(void *,const struct saturn_diagnostic *);
static struct saturn_diagnostic pending;
static unsigned ready,dispatching;
void saturn_diagnostic_release(void)
{context=0;publish=0;ready=dispatching=0;memset(&pending,0,sizeof pending);}
void saturn_diagnostic_bind(void *ctx,void (*callback)(void *,const struct saturn_diagnostic *))
{saturn_diagnostic_release();context=ctx;publish=callback;}
void SaturnOwnedDiagnostic(const char *text)
{
    if(!publish || dispatching || !text)return;
    if(ready){if(pending.dropped!=UINT32_MAX)++pending.dropped;return;}
    pending.size=sizeof pending;
    while(pending.length<SATURN_DIAGNOSTIC_TEXT-1u && text[pending.length]) {
        pending.text[pending.length]=text[pending.length];++pending.length;
    }
    pending.text[pending.length]=0;
    pending.truncated=text[pending.length]!=0;ready=1;
}
void saturn_diagnostic_flush(void)
{
    if(!ready || !publish || dispatching)return;
    struct saturn_diagnostic snapshot=pending;
    memset(&pending,0,sizeof pending);ready=0;dispatching=1;
    publish(context,&snapshot);dispatching=0;
}
