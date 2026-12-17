#include <alsa/asoundlib.h>
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
int main(void) {
 const char *runtime=getenv("XDG_RUNTIME_DIR"); if(!runtime)return 1;
 struct sockaddr_un addr={.sun_family=AF_UNIX};
 if(snprintf(addr.sun_path,sizeof(addr.sun_path),"%s/mixxx-keyboard-discovery.sock",runtime)>=(int)sizeof(addr.sun_path))return 1;
 int sock=socket(AF_UNIX,SOCK_DGRAM,0);if(sock<0)return 1;
 unlink(addr.sun_path);if(bind(sock,(struct sockaddr*)&addr,sizeof(addr))<0)return 1;chmod(addr.sun_path,0600);
 snd_seq_t *seq=NULL;if(snd_seq_open(&seq,"default",SND_SEQ_OPEN_DUPLEX,SND_SEQ_NONBLOCK)<0)return 2;
 snd_seq_set_client_name(seq,"Mixxx Keyboard Discovery");
 int port=snd_seq_create_simple_port(seq,"Discovery keyboard",SND_SEQ_PORT_CAP_READ|SND_SEQ_PORT_CAP_SUBS_READ|SND_SEQ_PORT_CAP_WRITE|SND_SEQ_PORT_CAP_SUBS_WRITE,SND_SEQ_PORT_TYPE_MIDI_GENERIC|SND_SEQ_PORT_TYPE_APPLICATION);
 if(port<0)return 3;
 int np=snd_seq_poll_descriptors_count(seq,POLLIN);struct pollfd *pfds=calloc((size_t)np+1,sizeof(*pfds));if(!pfds)return 4;
 pfds[0].fd=sock;pfds[0].events=POLLIN;snd_seq_poll_descriptors(seq,pfds+1,np,POLLIN);
 for(;;){int ready=poll(pfds,(nfds_t)np+1,-1);if(ready<0){if(errno==EINTR)continue;break;}
  if(pfds[0].revents&POLLIN){unsigned char pad;ssize_t n=recv(sock,&pad,1,0);if(n==1&&pad<8){snd_seq_event_t ev;snd_seq_ev_clear(&ev);snd_seq_ev_set_source(&ev,port);snd_seq_ev_set_subs(&ev);snd_seq_ev_set_direct(&ev);snd_seq_ev_set_noteon(&ev,7,pad,127);snd_seq_event_output_direct(seq,&ev);snd_seq_ev_set_noteon(&ev,7,pad,0);snd_seq_event_output_direct(seq,&ev);}}
  for(int i=1;i<=np;i++)if(pfds[i].revents&POLLIN){snd_seq_event_t *ev;while(snd_seq_event_input(seq,&ev)>=0)snd_seq_free_event(ev);}
 }
 free(pfds);snd_seq_close(seq);close(sock);unlink(addr.sun_path);return 0;
}
