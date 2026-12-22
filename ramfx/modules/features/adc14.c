#include "features.h"
#include "adc14.h"
#include <stdio.h>
#include <string.h>
#define ADC14_REQUEST "/tmp/fx30-adc14.request"
#define ADC14_STATUS  "/tmp/fx30-adc14.status"
static const char *command(unsigned mode){ switch(mode){case 0:return "PROBE";case 1:return "A100";case 2:return "A000";case 3:return "RESTORE";default:return NULL;} }
const char *ramfx_adc14_status(void){ static char status[32]; FILE *f=fopen(ADC14_STATUS,"r"); if(!f)return "No CP bridge"; if(!fgets(status,sizeof status,f)){fclose(f);return "Empty status";} fclose(f); status[strcspn(status,"\r\n")]=0; return status[0]?status:"Empty status"; }
const char *ramfx_adc14_select(unsigned mode){ const char *cmd=command(mode); if(!cmd)return "ADC14 invalid"; FILE *f=fopen(ADC14_REQUEST ".new","w"); if(!f)return "ADC14 bridge unavailable"; if(fprintf(f,"%s\n",cmd)<0||fclose(f)!=0){fclose(f);remove(ADC14_REQUEST ".new");return "ADC14 request failed";} if(rename(ADC14_REQUEST ".new",ADC14_REQUEST)!=0){remove(ADC14_REQUEST ".new");return "ADC14 request failed";} fprintf(stderr,"FX30_RAMFX_ADC14 request=%s status=%s\n",cmd,ramfx_adc14_status()); return NULL; }
