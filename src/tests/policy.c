#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "efi/policy.h"

static int cases;
#define EXPECT(x) do { ++cases; if (!(x)) { \
  fprintf(stderr, "failed line %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main(void) {
  Binding expected = { .kind={1}, .id={2}, .start=123, .blocks=8192, .name="FABL" };
  Candidate c[2] = {{.part=expected, .internal=1, .logical=1, .block_size=4096,
                      .available=1, .handle=(void *)1 }};
  EXPECT(choose_volume(&expected,c,1)==(void*)1);
  EXPECT(!choose_volume(&expected,c,0));
  c[1]=c[0]; c[1].handle=(void*)2;
  EXPECT(!choose_volume(&expected,c,2));
  c[1].part.id[3]=9;
  EXPECT(!choose_volume(&expected,c,2));
  c[1].internal=0;
  EXPECT(choose_volume(&expected,c,2)==(void*)1);
  c[1]=c[0]; c[1].part.name[0]='B';
  EXPECT(!choose_volume(&expected,c,2));
  c[0].available=0;
  EXPECT(!choose_volume(&expected,c,1));
  c[0].available=1; c[0].block_size=512;
  EXPECT(!choose_volume(&expected,c,1));
  c[0].block_size=4096; c[0].part.start++;
  EXPECT(!choose_volume(&expected,c,1));
  c[0].part.start--; c[0].part.kind[4]=12;
  EXPECT(!choose_volume(&expected,c,1));
  c[0].part=expected; c[0].part.blocks--;
  EXPECT(!choose_volume(&expected,c,1));
  c[0].part=expected; c[0].logical=0;
  EXPECT(!choose_volume(&expected,c,1));
  c[0].logical=1; c[0].internal=0;
  EXPECT(!choose_volume(&expected,c,1));

  Request r = {.stock=STOCK_NORMAL,.selected=LINUX,.settings_valid=1,.board_matches=1};
  EXPECT(decide(&r)==LINUX);
  r.stock=STOCK_UNCONFIRMED;
  EXPECT(decide(&r)==ANDROID);
  EXPECT(r.selected==LINUX);
  r.stock=STOCK_RECOVERY;
  EXPECT(decide(&r)==ANDROID);
  r.stock=STOCK_MERGING;
  EXPECT(decide(&r)==ANDROID);
  r.stock=STOCK_UNKNOWN;
  EXPECT(decide(&r)==ANDROID);
  r.stock=STOCK_NORMAL;
  EXPECT(decide(&r)==LINUX);
  r.settings_valid=0;
  EXPECT(decide(&r)==ANDROID);
  r.settings_valid=1; r.board_matches=0;
  EXPECT(decide(&r)==ANDROID);
  r.board_matches=1; r.selected=250;
  EXPECT(decide(&r)==ANDROID);
  r.selected=MENU;
  EXPECT(decide(&r)==MENU);
  r.selected=ANDROID;
  EXPECT(decide(&r)==ANDROID);
  EXPECT(decide(NULL)==ANDROID);

  EXPECT(entry_id("armada-ostree-13.conf"));
  EXPECT(!entry_id("../armada-ostree-13.conf"));
  EXPECT(!entry_id("armada-ostree-13.conf.new"));
  EXPECT(!entry_id("armada-ostree-.conf"));
  EXPECT(!entry_id("armada-ostree-1+0.conf"));
  EXPECT(!entry_id("armada-ostree-0.conf"));
  EXPECT(!entry_id("armada-ostree-01.conf"));
  EXPECT(!entry_id("armada-ostree-1/2.conf"));
  EXPECT(!entry_id("armada-ostree-123456789123456789123456789.conf"));
  EXPECT(!entry_id("armada-ostree-1234.efi"));
  printf("policy: %d checks passed\n",cases);
}
