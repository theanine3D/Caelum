/* One descriptive folder component; never interpret user text as a path. */
#ifndef PSO_CLIP_NAME_H
#define PSO_CLIP_NAME_H
#include <stddef.h>
#include <string.h>
#include <ctype.h>
#define CLIP_NAME_MAX 80
static inline const char* clip_name_check(const char* input,char out[CLIP_NAME_MAX+1]) {
    out[0]=0;
    while(*input==' ') input++;
    size_t n=strlen(input);while(n && input[n-1]==' ') n--;
    if(!n) return NULL; /* automatic timestamp name */
    if(n>CLIP_NAME_MAX) return "Folder names must be 80 characters or fewer.";
    for(size_t i=0;i<n;i++) {
        unsigned char c=(unsigned char)input[i];
        if(c>=128) return "Please use ASCII characters for the folder name.";
        if(c<32 || c==127 || strchr("<>:\"/\\|?*",c))
            return "Folder names cannot contain < > : \" / \\ | ? * or control characters.";
    }
    if(input[n-1]=='.') return "Folder names cannot end with a period.";
    char stem[CLIP_NAME_MAX+1];size_t k=0;
    while(k<n && input[k]!='.') { stem[k]=(char)toupper((unsigned char)input[k]);k++; }
    while(k && stem[k-1]==' ') k--;
    stem[k]=0;
    if(!strcmp(stem,"CON") || !strcmp(stem,"PRN") || !strcmp(stem,"AUX") || !strcmp(stem,"NUL") ||
       !strcmp(stem,"CONIN$") || !strcmp(stem,"CONOUT$") ||
       (k==4 && (!memcmp(stem,"COM",3) || !memcmp(stem,"LPT",3)) && stem[3]>='1' && stem[3]<='9'))
        return "That folder name is reserved by Windows.";
    memcpy(out,input,n);out[n]=0;return NULL;
}
#endif
