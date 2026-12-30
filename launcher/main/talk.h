// The assistant: asks a voice server at home and plays its answer. ui.c shows what is in here; talk.c fills it in.
#pragma once
#include <stdbool.h>
#include <stddef.h>

enum { TALK_IDLE, TALK_JOINING, TALK_LISTENING, TALK_THINKING, TALK_SPEAKING, TALK_FAILED };
#define TALK_SERVER 48
typedef struct {
    int state;
    float level;       // of the microphone, 0 to 1
    char heard[200];   // the question as the server understood it
    char said[1200];   // the answer so far
    int now;           // where the sentence that is being spoken begins in it
    const char *why;   // it failed
    bool replay;       // the question that was not understood can be played
} talk_t;
enum { ASK_START, ASK_SEND, ASK_STOP, ASK_LEAVE, ASK_REPLAY }; // listen to a question; that was all of it; never mind; the app was closed; play what was sent

void talk_start(void *(*alloc)(size_t));
// Where the conversation goes, if that is a secure address: then it works from any network, without asking the server's page
// again. That page is only asked where it was found, as another network may have somebody else at the same number.
typedef struct { char url[160], token[300], ssid[33]; } talk_place_t; // url "": not known
void talk_server(const char *address, const talk_place_t *known);  // like 192.168.1.20 or 192.168.1.20:8003, "" is none. known: from last time, or 0
void talk_network(const char *ssid);    // the Wi-Fi network in use, "" is none
bool talk_found(talk_place_t *out);     // true once after the place changed, to be stored
void talk_ask(int what);                // from the screens, never waits
bool talk_read(talk_t *out);            // copies the state if it changed since the last call
// What the server's language model asks of the board, which it does with "device tools". The screens' code grants it
enum { WISH_START, WISH_CHANGE, WISH_LIST };
typedef struct { int what, turn, seconds; char timer[24], action[12]; } wish_t; // timer: a name, a number of the list, or nothing. action: pause, resume, add or cancel
bool talk_wish(wish_t *w);                    // true once for each
void talk_granted(int turn, const char *how); // what became of it, in words for the language model
#define WISH_ANSWER 400
// talk_read.c: the server's messages
enum { HEARD_NOTHING, HEARD_HELLO, HEARD_QUESTION, HEARD_START, HEARD_SENTENCE, HEARD_STOP };
int talk_message(const char *json, char *text, size_t size); // text: the session, the question or the sentence
bool talk_place(const char *json, char *url, size_t nurl, char *token, size_t ntoken); // where to connect to
enum { ASKED_NOTHING, ASKED_HELLO, ASKED_TOOLS, ASKED_WISH, ASKED_OTHER };
int talk_asked(const char *json, int *id, wish_t *w); // a message about tools (JSON-RPC, as in the Model Context Protocol)
#define TALK_REPLY 2400
int talk_reply(char *out, size_t size, const char *session, int asked, int id, const char *text); // the answer to it, 0 if none is needed. text: the version for ASKED_HELLO, how it went for ASKED_WISH
typedef struct { float gain, peak; } louder_t;  // starts as { 1, 0 }
typedef struct { float lowest, before; int n, voiced, quiet; } ear_t; // starts as zeros
enum { EAR_VOICE, EAR_PAUSE, EAR_LONG_PAUSE, EAR_DONE };
int talk_ear(ear_t *e, const short *s, int n);  // one frame of 60 ms, before it is made louder: is somebody speaking, and was that all?
void talk_louder(louder_t *l, short *s, int n); // brings a quiet voice up to a level that servers understand
void talk_even(louder_t *l, short *s, int n);   // the same for people, more gently
