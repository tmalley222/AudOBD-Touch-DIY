// Touchscreen consent expires at power-off. Never start logging in a simulator.
void cardView() {
 sub("Card logging");
 const auto mode = cardState();
 const bool available = mode==CardState::Ready || mode==CardState::Recording;
 const char *reason = cx::blocked();
 gfxText("Experimental microSD",160,60,B17,P->warn,AL_CENTER);
 gfxText(cardStatus(),160,91,B20,P->ink,AL_CENTER);
 if (mode==CardState::Off) {
  gfxText("Saves unencrypted vehicle readings.",160,121,T15,P->mute,AL_CENTER);
  gfxText("Use a spare card. No GPS.",160,142,T15,P->mute,AL_CENTER);
  if (!reason) cx::button(8,181,304,"Enable this boot",A_CARD_ON,true);
 } else if (available) {
  char drops[48];snprintf(drops,sizeof(drops),"Dropped frames: %lu",(unsigned long)cardDrops());
  gfxText(drops,160,121,T15,P->mute,AL_CENTER);
  gfxText("Finish before removing power.",160,142,T15,P->mute,AL_CENTER);
  if (!reason) cx::button(8,181,304,"Finish logging",A_CARD_OFF,true);
 } else {
  const bool busy = mode==CardState::Checking || mode==CardState::Closing;
  gfxText(busy ? "Keep power connected." : "Power off before removing the card.",160,130,T15,P->mute,AL_CENTER);
  if (!busy) gfxText("Restart to try again.",160,153,T15,P->mute,AL_CENTER);
 }
 if (reason && (mode==CardState::Off || available)) gfxText(reason,160,205,B16,P->warn,AL_CENTER,304);
}
void cardIcon(int x) {
 const auto mode = cardState();
 const bool rec = mode==CardState::Recording;
 const bool fault = mode==CardState::Error || mode==CardState::Full || mode==CardState::Missing;
 const char *label = rec ? "REC" : fault ? "!" : "SD";
 gfxText(label,x,24,B15,rec ? P->bad : fault ? P->warn : P->acc,AL_CENTER,40);
 zone(x-22,0,44,38,A_VIEW,V_CARD);
}
