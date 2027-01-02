// Test host for the iPad simulator: loads DRMR's AUv3 the way a DAW does (out of process),
// runs a transport through it (with a tempo change, the Fill parameter and a slot-key note),
// drains it stopped, and only then believes the note counts. Checks the MIDI that comes back,
// saves/restores its state comparing the dictionaries, then shows its screen.
#import <AVFoundation/AVFoundation.h>
#import <AudioToolbox/AudioToolbox.h>
#import <CoreAudioKit/CoreAudioKit.h>
#import <UIKit/UIKit.h>
#include <atomic>
#include <vector>
#include <cmath>

static AUAudioUnit* unit;
static std::atomic<int> noteOns { 0 }, noteOffs { 0 }, lowVel { 0 }, highVel { 0 };

static void say (NSString* s) { fprintf (stderr, "SIMHOST %s\n", s.UTF8String); fflush (stderr); }

@interface Scene : UIResponder <UIWindowSceneDelegate>
@property (strong, nonatomic) UIWindow* window;
@end
@implementation Scene
- (void) scene: (UIScene*) scene willConnectToSession: (UISceneSession*) s options: (UISceneConnectionOptions*) o
{
    self.window = [[UIWindow alloc] initWithWindowScene: (UIWindowScene*) scene];
    self.window.rootViewController = [UIViewController new];
    self.window.rootViewController.view.backgroundColor = UIColor.darkGrayColor;
    [self.window makeKeyAndVisible];
    dispatch_after (dispatch_time (DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ [self load]; });
}

- (void) load
{
    AudioComponentDescription d = { 'aumi', 'DRMR', 'DrmR', 0, 0 };
    NSArray* found = [AVAudioUnitComponentManager.sharedAudioUnitComponentManager componentsMatchingDescription: d];
    say ([NSString stringWithFormat: @"components found: %lu", (unsigned long) found.count]);
    [AUAudioUnit instantiateWithComponentDescription: d options: kAudioComponentInstantiation_LoadOutOfProcess completionHandler: ^(AUAudioUnit* au, NSError* e)
    {
        if (au == nil) { say ([NSString stringWithFormat: @"FAILED to load: %@", e]); return; }
        unit = au;
        say ([NSString stringWithFormat: @"loaded: %@, MIDI outputs: %@", au.audioUnitName, au.MIDIOutputNames]);
        dispatch_async (dispatch_get_main_queue(), ^{ [self run]; });
    }];
}

- (void) run
{
    __block double beat = 0;
    __block double tempoNow = 120.0;
    __block double hostSample = 0;          // the transport's sample position, at the real sample rate
    __block BOOL transportMoving = YES;

    unit.MIDIOutputEventBlock = ^OSStatus (AUEventSampleTime, uint8_t, NSInteger n, const uint8_t* m)
    {
        if (n >= 3 && (m[0] & 0xF0) == 0x90 && m[2] > 0) { ++noteOns; if (m[2] < 50) ++lowVel; if (m[2] > 95) ++highVel; }
        else if (n >= 3 && ((m[0] & 0xF0) == 0x80 || (m[0] & 0xF0) == 0x90)) ++noteOffs;
        return noErr;
    };
    unit.musicalContextBlock = ^BOOL (double* tempo, double* num, NSInteger* den, double* pos, NSInteger* off, double* down)
    {
        if (tempo) *tempo = tempoNow; if (num) *num = 4; if (den) *den = 4; if (pos) *pos = beat; if (off) *off = 0; if (down) *down = floor (beat / 4) * 4;
        return YES;
    };
    unit.transportStateBlock = ^BOOL (AUHostTransportStateFlags* f, double* sample, double*, double*)
    { if (f) *f = transportMoving ? AUHostTransportStateMoving : 0; if (sample) *sample = hostSample; return YES; };

    NSError* e = nil;
    unit.maximumFramesToRender = 512;
    if (! [unit allocateRenderResourcesAndReturnError: &e]) { say ([NSString stringWithFormat: @"FAILED to allocate: %@", e]); return; }
    const double sr = unit.outputBusses.count > 0 ? unit.outputBusses[0].format.sampleRate : 48000;
    const UInt32 ch = unit.outputBusses.count > 0 ? unit.outputBusses[0].format.channelCount : 2;

    // the three host parameters, found by name (JUCE identifiers are just their indexes: on=0, slot=1, fill=2)
    AUParameter* powerParam = nil;
    AUParameter* fillParam = nil;
    AUParameter* slotParam = nil;
    for (AUParameter* prm in unit.parameterTree.allParameters)
    {
        say ([NSString stringWithFormat: @"param id=%@ name=%@", prm.identifier, prm.displayName]);
        if ([prm.identifier isEqualToString: @"0"] || [prm.displayName isEqualToString: @"Drummer On"]) powerParam = prm;
        if ([prm.identifier isEqualToString: @"2"] || [prm.displayName rangeOfString: @"Fill" options: NSCaseInsensitiveSearch].location != NSNotFound) fillParam = prm;
        if ([prm.identifier isEqualToString: @"1"] || [prm.displayName isEqualToString: @"Slot"]) slotParam = prm;
    }
    AUScheduleMIDIEventBlock scheduleMidi = unit.scheduleMIDIEventBlock;   // fetched before rendering, as a host should
    say ([NSString stringWithFormat: @"params fill=%@ slot=%@, midi input block=%@", fillParam ? @"yes" : @"NO", slotParam ? @"yes" : @"NO", scheduleMidi ? @"yes" : @"NO"]);

    AURenderBlock render = unit.renderBlock;
    std::vector<std::vector<float>> data (ch, std::vector<float> (512));
    std::vector<uint8_t> mem (sizeof (AudioBufferList) + ch * sizeof (AudioBuffer));
    auto* abl = (AudioBufferList*) mem.data();
    AudioTimeStamp ts = {}; ts.mFlags = kAudioTimeStampSampleTimeValid;
    OSStatus worst = noErr;
    auto renderFrames = [&]
    {
        abl->mNumberBuffers = ch;
        for (UInt32 c = 0; c < ch; ++c) abl->mBuffers[c] = { 1, 512 * sizeof (float), data[c].data() };
        AudioUnitRenderActionFlags flags = 0;
        const OSStatus r = render (&flags, &ts, 512, 0, abl, nil);
        if (r != noErr) worst = r;
        ts.mSampleTime += 512;
    };

    __block BOOL fillSent = NO, fillOffSent = NO, tempoChanged = NO, slotSent = NO, slotOffSent = NO;
    for (int i = 0; i < (int) (sr * 16 / 512); ++i)
    {
        hostSample = ts.mSampleTime;
        if (beat >= 8 && ! fillSent && fillParam != nil) { fillParam.value = 1.0f; fillSent = YES; say (@"fill parameter -> on"); }
        if (beat >= 8.5 && fillSent && ! fillOffSent && fillParam != nil) { fillParam.value = 0.0f; fillOffSent = YES; say (@"fill parameter -> off"); }
        if (beat >= 16 && ! tempoChanged) { tempoNow = 90; tempoChanged = YES; say (@"tempo -> 90 bpm"); }
        if (beat >= 20 && ! slotSent && scheduleMidi != nil)   // slot key for slot 4 (base C2=48 + 3), cable 0
        {
            const uint8_t on[] = { 0x90, 51, 100 };
            scheduleMidi (ts.mSampleTime + 64, 0, 3, on);
            slotSent = YES; say (@"slot-key note on (51)");
        }
        if (beat >= 22 && slotSent && ! slotOffSent && scheduleMidi != nil)
        {
            const uint8_t off[] = { 0x80, 51, 0 };
            scheduleMidi (ts.mSampleTime + 64, 0, 3, off);
            slotOffSent = YES; say (@"slot-key note off (51)");
        }
        renderFrames();
        beat += 512.0 / sr * (tempoNow / 60.0);
    }

    // Drain: stop the transport and keep rendering, so every ringing note gets its note-off.
    // Only after this are the counts believed — "still ringing" is a failure, not a pass.
    hostSample = ts.mSampleTime;
    transportMoving = NO;
    say (@"transport stopped, draining");
    for (int i = 0; i < (int) (sr / 512) + 4; ++i) { hostSample = ts.mSampleTime; renderFrames(); }
    say ([NSString stringWithFormat: @"rendered at %.0f Hz to beat %.1f, status %d, note-ons %d, note-offs %d, quiet %d, loud %d, fill=%d tempo-change=%d slot-key=%d",
          sr, beat, (int) worst, noteOns.load(), noteOffs.load(), lowVel.load(), highVel.load(), (int) (fillSent && fillOffSent), (int) tempoChanged, (int) (slotSent && slotOffSent)]);

    // State round-trip, honestly: save, change the slot parameter, restore, save again, compare dictionaries.
    NSDictionary* state = unit.fullState;
    BOOL stateSaved = state != nil && state.count > 0;
    say ([NSString stringWithFormat: @"saved state: %@ (%lu keys)", stateSaved ? @"yes" : @"NO", (unsigned long) state.count]);
    float slotBefore = -1.0f;
    if (slotParam != nil)
    {
        slotBefore = slotParam.value;
        const float lo = slotParam.minValue, hi = slotParam.maxValue;
        slotParam.value = slotBefore >= hi ? lo : slotBefore + 1.0f;
        say ([NSString stringWithFormat: @"slot parameter changed %.2f -> %.2f for the round-trip", slotBefore, slotParam.value]);
    }
    unit.fullState = state;
    // The restore lands on the plug-in's own thread (JUCE defers it to the message thread, which
    // re-syncs the slot parameter from the restored selection). Wait for that sync — bounded —
    // instead of trusting one fixed sleep, then let the restore pass finish.
    for (int i = 0; i < 50 && slotParam != nil && slotBefore >= 0.0f && (slotParam.value - slotBefore > 0.001f || slotBefore - slotParam.value > 0.001f); ++i)
        [NSThread sleepForTimeInterval: 0.1];
    [NSThread sleepForTimeInterval: 0.5];
    say ([NSString stringWithFormat: @"slot parameter after restore: %.4f (was %.4f)", slotParam != nil ? slotParam.value : -1.0f, slotBefore]);
    NSDictionary* restored = unit.fullState;
    const BOOL stateEqual = stateSaved && restored != nil && [state isEqualToDictionary: restored];
    say ([NSString stringWithFormat: @"state round-trip: %@ (%lu keys saved, %lu restored)", stateEqual ? @"equal" : @"DIFFERS", (unsigned long) state.count, (unsigned long) restored.count]);
    if (! stateEqual && restored != nil)
    {
        // Name the differing key(s) and, for a data blob, where they part company — a bare
        // DIFFERS would waste a whole CI cycle (the JUCE blob is XML text, so show the context).
        NSMutableSet* keys = [NSMutableSet setWithArray: state.allKeys];
        [keys unionSet: [NSSet setWithArray: restored.allKeys]];
        for (NSString* k in keys)
        {
            id a = state[k], b = restored[k];
            if ([a isEqual: b]) continue;
            say ([NSString stringWithFormat: @"state key '%@' differs (%@ vs %@)", k, a != nil ? [a class] : @"<missing>", b != nil ? [b class] : @"<missing>"]);
            if ([a isKindOfClass: NSData.class] && [b isKindOfClass: NSData.class])
            {
                const uint8_t* pa = (const uint8_t*) [a bytes];
                const uint8_t* pb = (const uint8_t*) [b bytes];
                const NSUInteger la = [a length], lb = [b length], lm = la < lb ? la : lb;
                NSUInteger i = 0;
                while (i < lm && pa[i] == pb[i]) ++i;
                NSString* (^ctx) (NSData*, NSUInteger) = ^NSString* (NSData* d, NSUInteger at)
                {
                    const NSUInteger len = [d length];
                    const NSUInteger lo = at > 30 ? at - 30 : 0, hi = (at + 50 < len) ? at + 50 : len;
                    NSString* s = [[NSString alloc] initWithBytes: (const char*) [d bytes] + lo length: hi - lo encoding: NSUTF8StringEncoding];
                    return s != nil ? [s stringByReplacingOccurrencesOfString: @"\n" withString: @" "] : @"<binary>";
                };
                say ([NSString stringWithFormat: @"state blob differs at byte %lu (lengths %lu vs %lu): saved '...%@...' restored '...%@...'",
                      (unsigned long) i, (unsigned long) la, (unsigned long) lb, ctx (a, i), ctx (b, i)]);
            }
        }
    }

    const BOOL slotRestored = slotParam != nil && std::abs (slotParam.value - slotBefore) < 0.001f;
    const BOOL exercised = powerParam != nil && slotRestored && fillSent && fillOffSent && tempoChanged && slotSent && slotOffSent && fillParam != nil && slotParam != nil && scheduleMidi != nil;
    const BOOL notesBalanced = noteOns.load() > 60 && noteOffs.load() == noteOns.load();
    const BOOL pass = worst == noErr && exercised && notesBalanced && stateEqual;

    [unit requestViewControllerWithCompletionHandler: ^(AUViewControllerBase* vc)
    {
        dispatch_async (dispatch_get_main_queue(), ^
        {
            if (vc == nil) { say (@"FAILED: no view"); return; }
            UIViewController* root = self.window.rootViewController;
            [root addChildViewController: vc];
            vc.view.frame = root.view.bounds; vc.view.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
            [root.view addSubview: vc.view]; [vc didMoveToParentViewController: root];
            say ([NSString stringWithFormat: @"%@", pass ? @"PASS" : @"FAILED"]);
        });
    }];
}
@end

@interface App : UIResponder <UIApplicationDelegate> @end
@implementation App
- (UISceneConfiguration*) application: (UIApplication*) a configurationForConnectingSceneSession: (UISceneSession*) s options: (UISceneConnectionOptions*) o
{ UISceneConfiguration* c = [[UISceneConfiguration alloc] initWithName: nil sessionRole: s.role]; c.delegateClass = Scene.class; return c; }
@end
int main (int c, char** v) { @autoreleasepool { return UIApplicationMain (c, v, nil, NSStringFromClass (App.class)); } }
