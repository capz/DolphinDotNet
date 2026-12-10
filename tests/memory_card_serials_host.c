/* Explicit synthetic native boundary for the managed serial success paths.
 * This fixture is never part of a production backend. The actual GameCube
 * header/SRAM reader is independently exercised by card_manager_test. */
#include "dnd_storage.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const unsigned char known_serials[20] = {
    0x00,0x11,0x22,0x33,0x89,0xab,0xcd,0xef,0x80,0xff,0xfe,0x7f,
    0xe2,0xa1,0xc3,0x87,0xf0,0xd5,0xb6,0x4f
};
static struct Card { int session, users; } cards[2];
static struct Manager { int token; bool removed; } managers[2];
static int next_session=1;
static unsigned card_fields[2],manager_fields[2];

void dnd_console_write_line(const char *text){puts(text);}
void dnd_console_write_managed_line(DndString *text){(void)text;}

static int output_serials(int slot,int fields,DndArray *output,unsigned *observed) {
    assert(slot>=0&&slot<2&&fields>=1&&fields<=3);
    assert(output&&output->element_size==1&&output->length==20);
    *observed|=1u<<fields;
    memset(output->data,0,20);
    if(slot==0) {
        if(fields&1)memcpy(output->data,known_serials,12);
        if(fields&2)memcpy(output->data+12,known_serials+12,8);
    }
    return 0;
}

bool dnd_card_mount(int device,DndString *game,DndString *company) {
    int slot=device-4;assert(slot>=0&&slot<2&&game&&company&&!managers[slot].token);
    if(!cards[slot].session)cards[slot].session=next_session++;
    cards[slot].users++;return true;
}
int dnd_card_session(int device) {
    int slot=device-4;assert(slot>=0&&slot<2);
    return cards[slot].session?cards[slot].session:-1001;
}
int dnd_card_validate_session(int device,int session) {
    int slot=device-4;
    return slot>=0&&slot<2&&session>0&&cards[slot].session==session?0:-1001;
}
bool dnd_storage_is_mounted(int device) {
    int slot=device-4;return slot>=0&&slot<2&&cards[slot].session>0;
}
void dnd_storage_unmount(int device) {
    int slot=device-4;assert(slot>=0&&slot<2);
    if(cards[slot].users>0&&--cards[slot].users==0)cards[slot].session=0;
}
int dnd_card_release(int device,int session) {
    if(!dnd_card_validate_session(device,session))dnd_storage_unmount(device);
    return 0;
}
int dnd_card_read_serials(int device,int session,int fields,DndArray *output) {
    if(dnd_card_validate_session(device,session)<0)return -1001;
    return output_serials(device-4,fields,output,&card_fields[device-4]);
}
int dnd_cmgr_open(int slot) {
    assert(slot>=0&&slot<2&&!cards[slot].session&&!managers[slot].token);
    managers[slot].token=next_session++;managers[slot].removed=false;
    return managers[slot].token;
}
static int manager_slot(int token) {
    for(int i=0;i<2;i++)if(token>0&&managers[i].token==token)return i;
    return -1;
}
int dnd_cmgr_stat(int token,int field) {
    int slot=manager_slot(token);if(slot<0||managers[slot].removed)return -1001;
    assert(field==0||field==4);return field==4?1:0;
}
int dnd_cmgr_read_serials(int token,int fields,DndArray *output) {
    int slot=manager_slot(token);if(slot<0||managers[slot].removed)return -1001;
    return output_serials(slot,fields,output,&manager_fields[slot]);
}
int dnd_cmgr_refresh(int token) {
    int slot=manager_slot(token);assert(slot>=0);
    managers[slot].removed=true;return -1001;
}
int dnd_cmgr_close(int token) {
    int slot=manager_slot(token);if(slot<0)return -1001;
    managers[slot].token=0;return 0;
}

extern intptr_t dnd_value_aot_entry(DndManagedHeap *heap);
int main(int argc,char **argv) {
    (void)argv;static unsigned char memory[512*1024];
    DndManagedHeap heap;dnd_managed_heap_init(&heap,memory,sizeof(memory));
    dnd_gc_set_stress(argc>1);
    intptr_t result=dnd_value_aot_entry(&heap);
    if(result||dnd_exception_pending()) {
        fprintf(stderr,"Card serial native smoke result=%ld exception=%d message=%s\n",
                (long)result,dnd_exception_kind(),dnd_exception_message());
        return 1;
    }
    for(int i=0;i<2;i++) {
        assert(!cards[i].session&&!cards[i].users&&!managers[i].token);
        assert(card_fields[i]==14&&manager_fields[i]==14);
    }
    printf("Card serial successful managed/native boundary passed (%zu collections).\n",heap.collections);
    return 0;
}
