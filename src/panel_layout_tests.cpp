#include "overlay_panel.cpp"
#include <iostream>

int main() {
 using namespace InteractionPanel;
 expanded=true;
 width=620;
 height=720;
 auto tabs=PageTabs(82);
 if(tabs.size()!=9 || FixedRowsEnd!=150)return 1;
 for(const auto& tab:tabs){
  page=tab.id;
  Build();
  if(rows.size()<=2 || rows[0].action!=Action::ActorBar || rows[1].action!=Action::Page)return 2;
 }
 // Audio management tab (page 8) quarter-column & pack row layout checks.
 {
  snapshot.draftTarget="chr_0005_chen";
  snapshot.audioAssets={{"builtin:light:moan","預設・少女叫床",0,true},{"user_1","自訂叫床",0,false},{"builtin:sfx:wet","預設・口交水聲",4,true}};
  snapshot.audioPacks={{"builtin:default_light","預設套組（少女）",{"builtin:light:moan","","",""},true},{"pack_1","測試套組",{"user_1","","",""},false}};
  snapshot.audioBoundPackId="pack_1";
  audioExpandedPacks.insert("pack_1");
  page=8;
  Build();
  auto qb=AudioQuarterBounds(0);
  if(AudioQuarterColumn(qb[0]+4,0)!=0||AudioQuarterColumn(qb[1]+4,0)!=1||AudioQuarterColumn(qb[2]+4,0)!=2||AudioQuarterColumn(qb[3]+4,0)!=3)return 27;
  auto pbL=AudioPackRowBounds(0,true);
  if(AudioPackRowColumn(pbL[0]+4,0,true)!=0||AudioPackRowColumn(pbL[1]+4,0,true)!=1||AudioPackRowColumn(pbL[2]+4,0,true)!=2)return 28;
  auto pbU=AudioPackRowBounds(0,false);
  if(AudioPackRowColumn(pbU[0]+4,0,false)!=0||AudioPackRowColumn(pbU[1]+4,0,false)!=1||AudioPackRowColumn(pbU[2]+4,0,false)!=2||AudioPackRowColumn(pbU[3]+4,0,false)!=3)return 29;
  auto sb=AudioPackSlotBounds(1);
  if(AudioPackSlotColumn(sb[0]+4,1)!=0||AudioPackSlotColumn(sb[1]+4,1)!=1||AudioPackSlotColumn(sb[2]+4,1)!=2||AudioPackSlotColumn(sb[3]+4,1)!=3)return 30;
  audioExpandedPacks.clear();
 }
 Row offset;
 offset.action=Action::AttachmentTuning;offset.slider=true;offset.low=-5;offset.high=5;offset.step=.1f;offset.index=2;
 rows={offset};
 static Command last{};
 execute=[](Command command){last=command;};
 if(StepButtonAt(offset,SliderStart(false,0)+5)!=-1 || StepButtonAt(offset,SliderEnd(false)-5)!=1)return 8;
 StepTune(0,1);StepTune(0,1);
 if(last.action!=Action::AttachmentTuning||last.index!=2||std::abs(last.value-.2f)>.0001f)return 9;
 rows[0].value=-5;StepTune(0,-1);if(last.value!=-5)return 10;
 rows[0].action=Action::ExternalValue;rows[0].step=1;StepTune(0,1);if(last.value!=-4)return 11;
 // Timeline slider − / + frame step buttons (replaces standalone 前一格 / 後一格 row).
 {
  Row seekRow;seekRow.action=Action::Seek;seekRow.slider=true;seekRow.depth=1;
  Row mainSeekRow;mainSeekRow.action=Action::MainSeek;mainSeekRow.slider=true;mainSeekRow.depth=1;
  rows={seekRow,mainSeekRow};
  if(!HasFineSteps(seekRow)||!HasFineSteps(mainSeekRow))return 31;
  if(StepButtonAt(seekRow,SliderStart(true,1)+5)!=-1||StepButtonAt(seekRow,SliderEnd(true)-5)!=1)return 32;
  if(StepButtonAt(mainSeekRow,SliderStart(true,1)+5)!=-1||StepButtonAt(mainSeekRow,SliderEnd(true)-5)!=1)return 33;
  StepTune(0,-1);if(last.action!=Action::Step||last.index!=-1)return 34;
  StepTune(0,1);if(last.action!=Action::Step||last.index!=1)return 35;
  StepTune(1,-1);if(last.action!=Action::MainStep||last.index!=-1)return 36;
  StepTune(1,1);if(last.action!=Action::MainStep||last.index!=1)return 37;
 }
 snapshot.pairedIds={"pair_1","pair_2"};snapshot.pairedNames={"Pair A","Pair B"};
 SyncPairExportSelection();
 if(SelectedPairExportCsv()!="pair_1,pair_2")return 12;
 pairExportSelected.erase("pair_1");
 if(SelectedPairExportCsv()!="pair_2")return 13;
 auto pb=PairListBounds();
 if(PairListColumn(pb[0]+4)!=0||PairListColumn(pb[1]+4)!=1||PairListColumn(pb[2]+4)!=2||PairListColumn(pb[3]+4)!=3)return 14;
 Row palmRow;palmRow.action=Action::HandBreastTuning;palmRow.index=0;palmRow.slider=true;palmRow.low=0;palmRow.high=150;palmRow.step=1.f;palmRow.value=85.f;
 Row offRow;offRow.action=Action::HandBreastTuning;offRow.index=1;offRow.slider=true;offRow.low=-8;offRow.high=8;offRow.step=.1f;offRow.value=0.f;
 rows={palmRow,offRow};
 StepTune(0,1);if(last.action!=Action::HandBreastTuning||last.index!=0||std::abs(last.value-86.f)>.001f||std::abs(rows[0].value-86.f)>.001f)return 15;
 StepTune(1,-1);if(last.action!=Action::HandBreastTuning||last.index!=1||std::abs(last.value+0.1f)>.001f||std::abs(rows[1].value+0.1f)>.001f)return 16;
 expanded=true;
 width=620;
 height=720;
 rows.clear();
 for(int i=0;i<200;++i){Row row;row.rowHeight=34;rows.push_back(row);}
 scroll=0;
 if(ScrollMaxOffset()<=0)return 17;
 auto bar=GetScrollbarLayout();
 if(!bar.visible||bar.trackTop!=FixedRowsEnd||bar.trackBottom!=height-66||bar.thumbTop!=bar.trackTop||bar.thumbBottom<=bar.thumbTop)return 18;
 if(!ScrollbarHit(width-10,bar.thumbTop+2)||ScrollbarHit(10,bar.thumbTop+2)||ScrollbarHit(width-10,bar.trackTop-1)||ScrollbarHit(width-10,bar.trackBottom))return 19;
 if(!BeginScrollbarPress(width-10,bar.thumbTop+2))return 20;
 const int travel=ScrollbarThumbTravel();
 if(travel<=0||!UpdateScrollbarDrag(bar.thumbTop+2+travel)||scroll!=ScrollMaxOffset())return 21;
 EndScrollbarDrag();
 if(GetScrollbarLayout().thumbBottom!=bar.trackBottom)return 22;
 if(ScrollbarScrollFromThumbTop(bar.trackTop)!=0)return 23;
 scroll=ScrollMaxOffset()/2;
 const auto mid=GetScrollbarLayout();
 if(mid.thumbTop<=mid.trackTop||mid.thumbTop>=mid.trackBottom)return 24;
 scroll=0;
 bar=GetScrollbarLayout();
 if(!BeginScrollbarPress(width-10,bar.trackBottom-1)||scroll<=0||!scrollDragging)return 25;
 EndScrollbarDrag();
 if(scrollDragging)return 26;
 std::cout << "Eight tabs, fine-step buttons and scrollbar passed.\n";
}
