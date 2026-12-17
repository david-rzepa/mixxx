#include <alsa/asoundlib.h>
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>
int main(void) {
 int sock=socket(AF_INET,SOCK_DGRAM,0); if(sock<0)return 1;
 struct sockaddr_in dst={.sin_family=AF_INET,.sin_port=htons(43851),.sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
 snd_seq_t *seq=NULL;
 if (snd_seq_open(&seq,"default",SND_SEQ_OPEN_INPUT,0)<0) {fprintf(stderr,"Cannot open ALSA sequencer\n");return 1;}
 snd_seq_set_client_name(seq,"Mixxx Transition Bridge");
 if (snd_seq_create_simple_port(seq,"Deck state",SND_SEQ_PORT_CAP_WRITE|SND_SEQ_PORT_CAP_SUBS_WRITE|SND_SEQ_PORT_CAP_READ|SND_SEQ_PORT_CAP_SUBS_READ,SND_SEQ_PORT_TYPE_MIDI_GENERIC|SND_SEQ_PORT_TYPE_APPLICATION)<0)return 2;
 printf("READY %d\n",snd_seq_client_id(seq));fflush(stdout);
 for(;;){snd_seq_event_t *ev=NULL;if(snd_seq_event_input(seq,&ev)<0)break;
  if(ev->type==SND_SEQ_EVENT_SYSEX&&ev->data.ext.len>=4){unsigned char *b=ev->data.ext.ptr;unsigned len=ev->data.ext.len;if(b[0]==0xf0&&b[1]==0x7d&&b[len-1]==0xf7){sendto(sock,b+2,len-3,0,(struct sockaddr*)&dst,sizeof(dst));}}
  snd_seq_free_event(ev);
 }snd_seq_close(seq);close(sock);return 0;
}
