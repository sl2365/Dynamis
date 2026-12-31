#include "../source/TemplateSequencer.h"
#include "../source/SequencerTrigger.h"
#include "../source/TemplateEnvelope.h"
#include "../source/SmoothKnobTravel.h"
#include <cassert>
#include <iostream>
struct Smoother {
 float current=0, target=0;
 void setCurrentAndTargetValue(float x) {current=target=x;}
 void setTargetValue(float x) {target=x;}
};
int main()
{
 using namespace templatefx::sequencer;
 static_assert(targets.size()==93);
 assert(targetChoiceForParameter("limTransientShape")==77);
 assert(targetChoiceForParameter("bypass")==bypassTargetChoice);
 assert(targetChoiceForParameter("compEnabled")==compPowerTargetChoice);
 assert(targetChoiceForParameter("mbHighBypass")==mbFirstPowerTargetChoice+2);
 assert(targetChoiceForParameter("envExternal")==envExternalTargetChoice);
 assert(isEnvelopeDestination(bypassTargetChoice) && isEnvelopeDestination(mbFirstPowerTargetChoice));
 assert(!isEnvelopeDestination(sequencerDepthTargetChoice) && !isEnvelopeDestination(envEnabledTargetChoice));
 assert(isTargetAssignmentId("envTarget1") && !isTargetAssignmentId("envTarget1_depth"));
 for (float canonical : {0.0f,0.25f,0.375f,0.5f,0.625f,0.75f,1.0f}) {
   std::array<ModulationFrame, bankCount> frames{};
   frames[0][bypassTargetChoice]={canonical,1,true,true,false};
   const bool on=std::abs(canonical*2-1)>=0.5f;
   for (float base : {0.0f,1.0f})
     assert(combineBypassAsPower(base,frames)==(on?0.0f:1.0f));
   frames[0][bypassTargetChoice].depth=0.49f;
   assert(combineBypassAsPower(0,frames)==0);
   assert(combineBypassAsPower(1,frames)==1);
 }
 for(double rate : {44100.0,48000.0,96000.0,192000.0}) {
   const auto zero=gateSmoothingCoefficient(0,rate), slow=gateSmoothingCoefficient(2,rate);
   assert(zero==1 && slow>0 && slow<1);
   const auto fast=gateSmoothingCoefficient(0.1f,rate);
   assert(fast>slow && fast<1);
   GateEnvelope gate;
   assert(gate.advance(0,slow,zero)==0);
   const auto soft=gate.advance(1,slow,zero); assert(soft>0 && soft<1);
   assert(gate.advance(1,zero,slow)==1);
   assert(gate.advance(0,slow,zero)==0);
   GateRouteEnvelopes routes;
   assert(routes.advance(0,0,zero,zero)[0]==0);
   const auto changed=routes.advance(2,0,zero,zero);
   assert(changed[0]==1 && changed[2]==0);
   routes.advance(3,0,zero,zero); assert(routes.open());
 }
 ModulationSample active{1,1,true,false,false};
 assert(hardStepModulation(active,false,0,0));
 assert(!hardStepModulation(active,false,0,0.1f));
 assert(hardStepModulation(active,true,1,1));
 active.depth=0; assert(!hardStepModulation(active,true,0,0));
 Smoother s; setModulatedTarget(s,0.7f,false); assert(s.current==0 && s.target==0.7f);
 setModulatedTarget(s,0.5f,true); assert(s.current==0.5f && s.target==0.5f);
 using namespace dca::sequencerTrigger;
 MidiPhraseTracker midi; assert(midi.noteOn(1,60)); assert(!midi.noteOn(1,64)); assert(!midi.noteOn(2,60));
 midi.noteOff(1,60); midi.allOff(1); assert(midi.held==1); midi.allOff(2); assert(midi.held==0); assert(midi.noteOn(1,62));
 Clock clock; assert(clock.select(Mode::step,0)); clock.advanceSteps(1); assert(clock.stepTick==0);
 clock.advanceSteps(1); assert(clock.stepTick==1); clock.advanceSteps(20); clock.constrainStep(4,4,true); assert(clock.stepTick==3);
 EnvelopeEdges edge; edge.observe(0.49f); assert(edge.rises==0); edge.observe(0.5f); assert(edge.rises==1);
 edge.observe(0.47f); assert(edge.high); edge.observe(0.45f); assert(!edge.high); edge.beginBlock(); edge.observe(0.6f); assert(edge.rises==1);
 using namespace templatefx::envelope;
 Detector detector; float detected=0;
 for(int i=0;i<4800;++i) detector.step(0,0.9f,0,0,false,false,1,timeCoefficient(10,48000),timeCoefficient(80,48000),detected);
 assert(detector.envelope>0.89f && detector.envelope<=0.9f);
 assert(modulate(0.5f,1,1)==1 && modulate(0.5f,1,-1)==0 && modulate(0.5f,1,0)==0.5f);
 std::cout<<"PASS: Template 0.1.91 target IDs, bypass polarity, hard steps, gate zero, chord and ENV triggers, detector\n";
}
