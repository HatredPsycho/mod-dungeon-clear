/*
 * mod-dungeon-clear — DcChatText.h
 *
 * What the bots say to the players, in French and German. The code speaks
 * English everywhere: that is what the log, the test harness and the run
 * records read. A line is put into the player's language only when it is sent,
 * by looking its English text up here; "{}" stands for a name or a number, and
 * comes in the same order in every language. A line that is not here goes out
 * in English.
 *
 * Changing an English line means changing it here too: tools/check_chat_text.py
 * checks that the sentences below still exist in the sources.
 *
 * Pure (no core types), unit tested in t/TestDcChatText.cpp.
 */

#ifndef _DC_CHAT_TEXT_H
#define _DC_CHAT_TEXT_H

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace DcChatText
{
// The client locales (LocaleConstant) with a translation.
constexpr int FRENCH = 2;
constexpr int GERMAN = 3;

struct Line
{
    std::string_view english;
    std::string_view french;
    std::string_view german;
};

// The first line that fits is taken: of two that fit the same text, the more precise one comes first.
inline constexpr Line LINES[] = {
    {"the next boss",
     "le prochain boss",
     "der nächste Boss"},
    {"none",
     "aucun",
     "keiner"},
    {"on",
     "activé",
     "an"},
    {"off",
     "désactivé",
     "aus"},
    {"Normal",
     "normaux",
     "normale"},
    {"Heroic",
     "héroïques",
     "heroische"},
    {"Mythic",
     "mythiques",
     "mythische"},
    {"no navigable route",
     "aucun chemin praticable",
     "kein begehbarer Weg"},
    {"Dungeon clear enabled. Heading to {}.",
     "Dungeon Clear activé. Direction : {}.",
     "Dungeon Clear ist an. Nächstes Ziel: {}."},
    {"Dungeon clear enabled — {}. Heading to {}.",
     "Dungeon Clear activé ({}). Direction : {}.",
     "Dungeon Clear ist an ({}). Nächstes Ziel: {}."},
    {"The Brazier of Madness calls nobody. I go on without {}.",
     "Le Brasero de la folie n'appelle personne. Je continue sans {}.",
     "Das Kohlenbecken des Wahnsinns ruft niemanden. Ich mache ohne {} weiter."},
    {"The Blood Filled Orb calls nobody. I go on without {}.",
     "L'Orbe empli de sang n'appelle personne. Je continue sans {}.",
     "Die Blutgefüllte Kugel ruft niemanden. Ich mache ohne {} weiter."},
    {"Bosses left out: {}. Say 'dc go <boss>' to go for one.",
     "Boss laissés de côté : {}. Dis 'dc go <boss>' pour en faire un.",
     "Bosse ausgelassen: {}. Sag 'dc go <boss>', um einen davon zu machen."},
    {"Still skipped: {}. Say 'dc go <boss>' to go back for one.",
     "Boss toujours ignorés : {}. Dis 'dc go <boss>' pour y retourner.",
     "Weiterhin übersprungen: {}. Sag 'dc go <boss>', um einen davon nachzuholen."},
    {"{} has left: {} leads the clear now.",
     "{} est parti : {} mène maintenant le donjon.",
     "{} ist gegangen: {} führt jetzt den Dungeon an."},
    {"{} has left the group: the clear has no tank bot any more.",
     "{} a quitté le groupe : il n'y a plus de bot tank pour mener le donjon.",
     "{} hat die Gruppe verlassen: Kein Tank-Bot führt den Dungeon mehr an."},
    {"{} is Main Tank and leads the clear now.",
     "{} est Main Tank et mène maintenant le donjon.",
     "{} ist Main Tank und führt jetzt den Dungeon an."},
    {"Dungeon clear disabled.",
     "Dungeon Clear désactivé.",
     "Dungeon Clear ist aus."},
    {"All bosses cleared!",
     "Tous les boss sont vaincus !",
     "Alle Bosse sind besiegt!"},
    {"Dungeon clear paused.",
     "Dungeon Clear en pause.",
     "Dungeon Clear pausiert."},
    {"Resumed. Heading to {}.",
     "On repart. Direction : {}.",
     "Es geht weiter. Nächstes Ziel: {}."},
    {"Door opened — resuming. Heading to {}.",
     "La porte est ouverte, on repart. Direction : {}.",
     "Die Tür ist offen, es geht weiter. Nächstes Ziel: {}."},
    {"Dungeon clear: {}. Next boss: {}. Skipped: {}. Stalled: {}",
     "Dungeon Clear : {}. Prochain boss : {}. Ignorés : {}. Bloqué : {}",
     "Dungeon Clear: {}. Nächster Boss: {}. Übersprungen: {}. Blockiert: {}"},
    {"Dungeon clear: {}. Next boss: {}. Skipped: {}.",
     "Dungeon Clear : {}. Prochain boss : {}. Ignorés : {}.",
     "Dungeon Clear: {}. Nächster Boss: {}. Übersprungen: {}."},
    {"Dungeon clear wing: {}. Wings: {}.",
     "Aile choisie : {}. Ailes possibles : {}.",
     "Gewählter Flügel: {}. Verfügbar: {}."},
    {"Switching the run to {}.",
     "On passe à l'aile {}.",
     "Wir wechseln zum Flügel {}."},
    {"Targeting boss: {}. Navigating...",
     "Cap sur {}.",
     "Wir gehen zu {}."},
    {"Skipped event '{}'.",
     "Événement « {} » passé.",
     "Event „{}“ übersprungen."},
    {"Skipped {}. No bosses left — disabling.",
     "{} est passé. Plus aucun boss, Dungeon Clear s'arrête.",
     "{} übersprungen. Kein Boss mehr übrig, Dungeon Clear ist jetzt aus."},
    {"Skipped {}. Heading to {}.",
     "{} est passé. Direction : {}.",
     "{} übersprungen. Nächstes Ziel: {}."},
    {"Hakkar is stronger while {} lives. Say 'dc go <boss>' to go back.",
     "Hakkar est plus fort tant que {} est en vie. Dis 'dc go <boss>' pour y retourner.",
     "Hakkar ist stärker, solange {} lebt. Sag 'dc go <boss>', um zurückzugehen."},
    {"Advanced pull enabled.",
     "Pull avancé activé.",
     "Erweiterter Pull ist an."},
    {"Fast pulls: straight into every pack.",
     "Pulls rapides : le tank fonce sur chaque pack.",
     "Schnelle Pulls: Der Tank stürmt in jeden Pack."},
    {"Fast pulls: straight into every pack (applies when dungeon clear starts).",
     "Pulls rapides : le tank fonce sur chaque pack (au lancement de Dungeon Clear).",
     "Schnelle Pulls: Der Tank stürmt in jeden Pack (ab dem Start von Dungeon Clear)."},
    {"Advanced pull disabled.",
     "Pull avancé désactivé.",
     "Erweiterter Pull ist aus."},
    {"Advanced pull set to dynamic (auto-deciding Leeroy vs pull per pack).",
     "Pull avancé en mode dynamique (le tank choisit pour chaque pack).",
     "Erweiterter Pull steht auf dynamisch (der Tank entscheidet bei jedem Pack)."},
    {"Advanced pull enabled (applies when dungeon clear starts).",
     "Pull avancé activé (au lancement de Dungeon Clear).",
     "Erweiterter Pull ist an (ab dem Start von Dungeon Clear)."},
    {"Advanced pull disabled (applies when dungeon clear starts).",
     "Pull avancé désactivé (au lancement de Dungeon Clear).",
     "Erweiterter Pull ist aus (ab dem Start von Dungeon Clear)."},
    {"Advanced pull set to dynamic (auto-deciding Leeroy vs pull per pack) (applies when dungeon clear starts).",
     "Pull avancé en mode dynamique (le tank choisit pour chaque pack), au lancement de Dungeon Clear.",
     "Erweiterter Pull steht auf dynamisch (der Tank entscheidet bei jedem Pack), ab dem Start von Dungeon Clear."},
    {"Repathing around {} — nudging onto the navmesh.",
     "Je cherche un autre passage vers {}.",
     "Ich suche einen anderen Weg zu {}."},
    {"Waiting at {} — hit Resume when your party is ready.",
     "J'attends devant {}. Appuie sur Reprendre quand le groupe est prêt.",
     "Ich warte bei {}. Drück auf Resume, wenn die Gruppe bereit ist."},
    {"{} can't be attacked: something still hides or protects this boss. Paused — Resume to try again, or say 'dc skip'.",
     "Impossible d'attaquer {} : quelque chose cache ou protège encore ce boss. En pause : appuie sur Reprendre pour réessayer, ou dis 'dc skip'.",
     "{} ist nicht angreifbar: Etwas versteckt oder schützt diesen Boss noch. Pause: Drück auf Resume für einen neuen Versuch oder sag 'dc skip'."},
    {"{} keeps leaving the fight unharmed ({} tries). Paused — Resume to try again, or say 'dc skip'.",
     "{} quitte chaque combat sans une égratignure ({} essais). En pause : appuie sur Reprendre pour réessayer, ou dis 'dc skip'.",
     "{} verlässt jeden Kampf unverletzt ({} Versuche). Pause: Drück auf Resume für einen neuen Versuch oder sag 'dc skip'."},
    {"The fight at {} keeps starting over and gets nowhere ({} tries). Paused — Resume to try again, or say 'dc skip'.",
     "Le combat à l'étape « {} » recommence sans cesse et n'avance pas ({} essais). En pause : appuie sur Reprendre pour réessayer, ou dis 'dc skip'.",
     "Der Kampf bei {} fängt immer wieder von vorn an und bringt nichts ({} Versuche). Pause: Drück auf Resume für einen neuen Versuch oder sag 'dc skip'."},
    {"The fight with {} is not progressing: no enemy in it has lost ground for {} min. Paused — Resume to try again, or say 'dc skip'.",
     "Le combat contre {} n'avance pas : aucun ennemi n'a perdu de vie depuis {} min. En pause : appuie sur Reprendre pour réessayer, ou dis 'dc skip'.",
     "Der Kampf gegen {} kommt nicht voran: Seit {} Min. hat kein Gegner Leben verloren. Pause: Drück auf Resume für einen neuen Versuch oder sag 'dc skip'."},
    {"Still stuck at {} and nobody answered — dungeon clear disabled. Type 'dc on' when ready to resume.",
     "Toujours bloqué à {} et personne n'a répondu, Dungeon Clear s'arrête. Dis 'dc on' pour reprendre.",
     "Immer noch bei {} festgefahren und niemand hat geantwortet. Dungeon Clear ist jetzt aus. Sag 'dc on', wenn es weitergehen soll."},
    {"I can't get the fight with {} started. Paused — Resume to try again, or say 'dc skip'.",
     "Je n'arrive pas à lancer le combat contre {}. En pause : appuie sur Reprendre pour réessayer, ou dis 'dc skip'.",
     "Ich bekomme den Kampf gegen {} nicht gestartet. Pause: Drück auf Resume für einen neuen Versuch oder sag 'dc skip'."},
    {"Clearing path — pulling {}.",
     "Je dégage le passage : {}.",
     "Ich räume den Weg frei: {}."},
    {"Reached {} — continuing.",
     "{} : c'est fait, on continue.",
     "{}: erledigt, es geht weiter."},
    {"Event '{}' done — continuing.",
     "Événement « {} » terminé, on continue.",
     "Event „{}“ erledigt, es geht weiter."},
    {"Couldn't fully clear the room before {} — pulling anyway (some adds will join).",
     "Je n'ai pas pu vider toute la salle avant {}. Je pull quand même, des adds viendront.",
     "Ich konnte den Raum vor {} nicht komplett clearen. Ich pulle trotzdem, es kommen noch Adds dazu."},
    {"Mustering at {} — topping off before the pull.",
     "Rassemblement devant {} : on regen avant le pull.",
     "Sammeln bei {}: erst reggen, dann pullen."},
    {"Broke combat with {} unreachable enemy.",
     "Combat rompu avec {} ennemi hors d'atteinte.",
     "Kampf mit {} unerreichbaren Gegner beendet."},
    {"Broke combat with {} unreachable enemies.",
     "Combat rompu avec {} ennemis hors d'atteinte.",
     "Kampf mit {} unerreichbaren Gegnern beendet."},
    {"Rescued {} stuck party member.",
     "{} membre coincé ramené au groupe.",
     "{} feststeckendes Mitglied zur Gruppe geholt."},
    {"Rescued {} stuck party members.",
     "{} membres coincés ramenés au groupe.",
     "{} feststeckende Mitglieder zur Gruppe geholt."},
    {"A door blocks the path to {} and I can't open it. Paused — open it and hit Resume.",
     "Une porte bloque le chemin vers {} et je ne peux pas l'ouvrir. En pause : ouvre-la, puis appuie sur Reprendre.",
     "Eine Tür versperrt den Weg zu {} und ich kann sie nicht öffnen. Pause: Öffne sie und drück auf Resume."},
    {"The door to {} opens with an event nobody has started. I open it in {} seconds. To do it yourself, say \"dc pause\": I go on once it is open.",
     "La porte vers {} s'ouvre par un événement que personne n'a lancé. Je l'ouvre dans {} secondes. Pour le faire toi-même, dis « dc pause » : je repars dès qu'elle est ouverte.",
     "Die Tür zu {} öffnet sich durch ein Ereignis, das niemand gestartet hat. Ich öffne sie in {} Sekunden. Willst du es selbst tun, sag „dc pause“: Ich gehe weiter, sobald sie offen ist."},
    {"The door to {} won't open for me. Paused — open it (or finish its event) and hit Resume.",
     "La porte vers {} ne s'ouvre pas pour moi. En pause : ouvre-la (ou termine son événement), puis appuie sur Reprendre.",
     "Die Tür zu {} geht bei mir nicht auf. Pause: Öffne sie (oder schließ ihr Event ab) und drück auf Resume."},
    {"Opening the door to {}.",
     "J'ouvre la porte vers {}.",
     "Ich öffne die Tür zu {}."},
    {"Still waiting: a closed door is blocking the path.",
     "J'attends toujours : une porte fermée bloque le chemin.",
     "Ich warte noch: Eine geschlossene Tür versperrt den Weg."},
    {"Waiting for {}, {} yards away.",
     "J'attends {}, à {} mètres d'ici.",
     "Ich warte auf {}, {} Meter entfernt."},
    {"The group crosses here once you leave the controls alone for {} seconds.",
     "Le groupe traverse ici dès que tu ne touches plus aux commandes pendant {} secondes.",
     "Die Gruppe geht hier hinüber, sobald du die Steuerung {} Sekunden lang loslässt."},
    {"I still can't reach {}. I'll go on to the next boss in {} seconds; say 'dc pause' to stay.",
     "Je n'arrive toujours pas à atteindre {}. Je passe au boss suivant dans {} secondes ; dis 'dc pause' pour rester.",
     "Ich komme immer noch nicht zu {}. In {} Sekunden gehe ich zum nächsten Boss; sag 'dc pause', um zu bleiben."},
    {"Tried to swim across but got stuck underwater. Use 'dc skip' to move on.",
     "J'ai essayé de traverser à la nage et je suis coincé sous l'eau. Dis 'dc skip' pour passer à la suite.",
     "Ich wollte hinüberschwimmen und stecke unter Wasser fest. Sag 'dc skip', um weiterzugehen."},
    {"Can't reach {}: not spawned on this map. Use 'dc skip' to move to the next boss.",
     "Je ne peux pas atteindre {} : absent de cette carte. Dis 'dc skip' pour passer au boss suivant.",
     "Ich komme nicht zu {}: hier nicht gespawnt. Sag 'dc skip' für den nächsten Boss."},
    {"Can't reach {}: the route dead-ends short of it (likely on a ledge or across a gap the navmesh doesn't span). Use 'dc skip' to move to the next boss.",
     "Je ne peux pas atteindre {} : le chemin s'arrête avant. Dis 'dc skip' pour passer au boss suivant.",
     "Ich komme nicht zu {}: Der Weg endet vorher. Sag 'dc skip' für den nächsten Boss."},
    {"Can't path to {}: {}. I'll try to clear intervening mobs; if that doesn't help, 'dc skip' to move on.",
     "Je ne trouve pas de chemin vers {} ({}). J'essaie de vider les ennemis en route ; sinon, dis 'dc skip' pour passer à la suite.",
     "Ich finde keinen Weg zu {} ({}). Ich versuche, die Mobs dazwischen zu clearen; hilft das nicht, sag 'dc skip'."},
    {"Can't pull {} back to safe ground (the drag kept failing). Use 'dc skip' to move to the next boss.",
     "Je n'arrive pas à ramener {} en lieu sûr. Dis 'dc skip' pour passer au boss suivant.",
     "Ich kann {} nicht an einen sicheren Ort ziehen. Sag 'dc skip' für den nächsten Boss."},
    {"Stuck near {} — not making forward progress. I'll try to clear nearby mobs; use 'dc skip' if it persists.",
     "Je n'avance plus près de {}. J'essaie de vider les ennemis autour ; dis 'dc skip' si ça dure.",
     "Ich stecke bei {} fest. Ich versuche, die Mobs in der Nähe zu clearen; sag 'dc skip', wenn das nicht hilft."},
    {"Stuck near {} — I have a path but movement isn't progressing. I'll try to clear nearby mobs; use 'dc skip' if it persists.",
     "Je n'avance plus près de {}. J'essaie de vider les ennemis autour ; dis 'dc skip' si ça dure.",
     "Ich stecke bei {} fest. Ich versuche, die Mobs in der Nähe zu clearen; sag 'dc skip', wenn das nicht hilft."},
    {"Stuck off the route to {} — I can't path back to it from here. I'll try to clear nearby mobs; use 'dc skip' if it persists.",
     "J'ai quitté le chemin vers {} et je n'arrive pas à y revenir. J'essaie de vider les ennemis autour ; dis 'dc skip' si ça dure.",
     "Ich bin vom Weg zu {} abgekommen und finde nicht zurück. Ich versuche, die Mobs in der Nähe zu clearen; sag 'dc skip', wenn das nicht hilft."},
    {"Can't find a next boss: all remaining bosses are marked dead or skipped — try 'dc bosses' to inspect.",
     "Plus de boss à faire : tous sont morts ou passés. Dis 'dc bosses' pour voir la liste.",
     "Kein weiterer Boss: Alle sind tot oder übersprungen. Sag 'dc bosses' für die Liste."},
    {"Escort stalled: I can't keep up with {}. Clear my path and I'll continue, or `dc skip`.",
     "Escorte bloquée : je n'arrive pas à suivre {}. Dégage le passage et je continue, ou dis 'dc skip'.",
     "Eskorte blockiert: Ich komme {} nicht hinterher. Mach den Weg frei, dann geht es weiter, oder sag 'dc skip'."},
    {"I can't progress the event at {} on my own. Sort it and I'll continue, or `dc skip`.",
     "Je n'arrive pas à faire avancer seul l'événement {}. Règle-le et je continue, ou dis 'dc skip'.",
     "Beim Event {} komme ich allein nicht weiter. Kümmere dich darum, dann mache ich weiter, oder sag 'dc skip'."},
    {"I can't progress the event '{}' on my own. Sort it and I'll continue, or `dc skip`.",
     "Je n'arrive pas à faire avancer seul l'événement « {} ». Règle-le et je continue, ou dis 'dc skip'.",
     "Beim Event „{}“ komme ich allein nicht weiter. Kümmere dich darum, dann mache ich weiter, oder sag 'dc skip'."},
    {"Medivh's shield hit 0 — the Dark Portal event failed",
     "Le bouclier de Medivh est tombé à 0 : l'événement de la Porte des ténèbres a échoué.",
     "Medivhs Schild ist auf 0 gefallen: Das Event am Dunklen Portal ist gescheitert."},
    {"Party restored — resuming.",
     "Le groupe est debout, on repart.",
     "Die Gruppe steht wieder, es geht weiter."},
    {"{} died and the encounter won't allow a resurrection — carrying on without them.",
     "{} est à terre et ce combat interdit la résurrection. On continue sans son aide.",
     "{} ist tot und in diesem Kampf geht keine Wiederbelebung. Wir machen ohne weiter."},
    {"{} died among enemies we haven't pulled — carrying on without them rather than walk into the pack.",
     "{} est à terre au milieu d'ennemis pas encore pull. On continue sans son aide plutôt que de tous les attirer.",
     "{} liegt mitten in Gegnern, die wir noch nicht gepullt haben. Wir gehen weiter, statt alle zu pullen."},
    {"{} died — waiting for you to resurrect them ({}s).",
     "{} est à terre. À toi de ressusciter, j'attends ({} s).",
     "{} ist tot. Bitte wiederbeleben, ich warte ({} s)."},
    {"{} died and no one left can resurrect — finishing this fight first.",
     "{} est à terre et personne ne peut ressusciter. On finit d'abord ce combat.",
     "{} ist tot und niemand kann wiederbeleben. Wir machen erst diesen Kampf fertig."},
    {"{} died — {} is coming to resurrect them.",
     "{} est à terre. {} arrive pour la résurrection.",
     "{} ist tot. {} kommt zum Wiederbeleben."},
    {"The party wiped — dungeon clear disabled. Raise the dead, then type 'dc on' to resume.",
     "Wipe ! Dungeon Clear s'arrête. Relève les morts, puis dis 'dc on' pour reprendre.",
     "Wipe! Dungeon Clear ist jetzt aus. Belebe die Toten wieder und sag dann 'dc on'."},
    {"{} died and no one left alive can resurrect — dungeon clear disabled. Raise the dead, then type 'dc on' to resume.",
     "{} est à terre et personne ne peut ressusciter, Dungeon Clear s'arrête. Relève les morts, puis dis 'dc on' pour reprendre.",
     "{} ist tot und niemand kann mehr wiederbeleben. Dungeon Clear ist jetzt aus. Belebe die Toten wieder und sag dann 'dc on'."},
    {"Couldn't get {} resurrected in time — dungeon clear disabled. Raise the dead, then type 'dc on' to resume.",
     "Trop tard pour ressusciter {}, Dungeon Clear s'arrête. Relève les morts, puis dis 'dc on' pour reprendre.",
     "{} wurde nicht rechtzeitig wiederbelebt. Dungeon Clear ist jetzt aus. Belebe die Toten wieder und sag dann 'dc on'."},
    {"The party keeps dying again after each resurrection ({} is down again) — something here kills out of combat. Dungeon clear disabled. Move away and type 'dc on' when ready to resume.",
     "Le groupe meurt après chaque résurrection ({} est encore à terre) : quelque chose nous tue ici, même hors combat. Dungeon Clear s'arrête. Éloigne-toi et dis 'dc on' pour reprendre.",
     "Die Gruppe stirbt nach jeder Wiederbelebung ({} liegt schon wieder): Irgendwas tötet uns hier auch außerhalb des Kampfes. Dungeon Clear ist jetzt aus. Geh weg von hier und sag 'dc on'."},
    {"Nobody left can resurrect — {} comes back from the entrance.",
     "Personne ne peut ressusciter : {} revient depuis l'entrée.",
     "Niemand kann mehr wiederbeleben: {} kommt vom Eingang zurück."},
    {"The raid wiped — regrouping at the entrance and continuing.",
     "Wipe ! On se regroupe à l'entrée et on continue.",
     "Wipe! Wir sammeln uns am Eingang und machen weiter."},
    {"{} cleared — continuing into {}.",
     "{} : c'est fini, on continue dans {}.",
     "{} ist geschafft, weiter geht es mit {}."},
    {"Left the dungeon — dungeon clear disabled.",
     "Nous avons quitté le donjon, Dungeon Clear s'arrête.",
     "Wir haben den Dungeon verlassen. Dungeon Clear ist jetzt aus."},
    {"{} died — dungeon clear disabled. Raise the dead, then type 'dc on' to resume.",
     "{} est à terre, Dungeon Clear s'arrête. Relève les morts, puis dis 'dc on' pour reprendre.",
     "{} ist tot. Dungeon Clear ist jetzt aus. Belebe die Toten wieder und sag dann 'dc on'."},
    {"Not authorized to enable dungeon clear",
     "Tu n'as pas le droit de lancer Dungeon Clear.",
     "Du darfst Dungeon Clear nicht starten."},
    {"Not authorized to disable dungeon clear",
     "Tu n'as pas le droit d'arrêter Dungeon Clear.",
     "Du darfst Dungeon Clear nicht ausschalten."},
    {"Not authorized to pause dungeon clear",
     "Tu n'as pas le droit de mettre Dungeon Clear en pause.",
     "Du darfst Dungeon Clear nicht pausieren."},
    {"Not authorized to change the dungeon clear wing",
     "Tu n'as pas le droit de changer d'aile.",
     "Du darfst den Flügel nicht wechseln."},
    {"Not authorized to toggle advanced pull",
     "Tu n'as pas le droit de régler le pull avancé.",
     "Du darfst den erweiterten Pull nicht umstellen."},
    {"Not authorized to run go command",
     "Tu n'as pas le droit d'envoyer le tank à un boss.",
     "Du darfst den Tank nicht zu einem Boss schicken."},
    {"Not authorized to skip",
     "Tu n'as pas le droit de passer un boss.",
     "Du darfst keinen Boss überspringen."},
    {"No tank in the party: the role is read from talents and spec.",
     "Aucun tank dans le groupe : le rôle se lit dans les talents et la spécialisation.",
     "Kein Tank in der Gruppe: Die Rolle ergibt sich aus Talenten und Spezialisierung."},
    {"Not in a dungeon.",
     "Nous ne sommes pas dans un donjon.",
     "Wir sind in keinem Dungeon."},
    {"{} is Main Tank: DC follows their lead. Say \"tank main off\" first to let DC run the dungeon.",
     "{} est Main Tank : Dungeon Clear suit. Dis d'abord \"tank main off\" pour laisser Dungeon Clear mener.",
     "{} ist Main Tank: Dungeon Clear folgt. Sag zuerst \"tank main off\", damit Dungeon Clear führt."},
    {"Not available in this instance.",
     "Pas disponible dans cette instance.",
     "In dieser Instanz nicht verfügbar."},
    {"Dungeon clear is not enabled for {} dungeons on this realm.",
     "Dungeon Clear n'est pas ouvert aux donjons {} sur ce royaume.",
     "Dungeon Clear ist auf diesem Realm für {} Dungeons nicht freigegeben."},
    {"No bosses found for this map.",
     "Aucun boss connu ici.",
     "Hier ist kein Boss bekannt."},
    {"{} is dead — rez and try again.",
     "{} est à terre : ressuscite d'abord, puis réessaie.",
     "{} ist tot: Erst wiederbeleben, dann noch einmal versuchen."},
    {"Dungeon clear is not enabled. Please enable it first.",
     "Dungeon Clear n'est pas lancé. Dis d'abord 'dc on'.",
     "Dungeon Clear läuft nicht. Sag zuerst 'dc on'."},
    {"Dungeon clear is not enabled.",
     "Dungeon Clear n'est pas lancé.",
     "Dungeon Clear läuft nicht."},
    {"No current boss to skip.",
     "Aucun boss à passer.",
     "Kein Boss zum Überspringen."},
    {"This dungeon has no wing to choose.",
     "Ce donjon n'a pas d'aile à choisir.",
     "Dieser Dungeon hat keine Flügel zur Auswahl."},
    {"'{}' is not a wing of this dungeon — use one of: {}.",
     "« {} » n'est pas une aile de ce donjon. Choisis parmi : {}.",
     "„{}“ ist kein Flügel dieses Dungeons. Wähle aus: {}."},
    {"Usage: .dc go <boss name or entry>",
     "Utilisation : .dc go <nom ou numéro du boss>",
     "Verwendung: .dc go <Name oder Nummer des Bosses>"},
    {"Could not switch the run to {}.",
     "Impossible de passer à l'aile {}.",
     "Der Wechsel zum Flügel {} ist nicht möglich."},
    {"{} happens on the way — there's no separate spot to send the tank to.",
     "{} se fait en chemin, il n'y a pas d'endroit précis où envoyer le tank.",
     "{} kommt unterwegs dran, dafür gibt es keinen eigenen Ort."},
    {"Several bosses match: {}",
     "Plusieurs boss correspondent : {}",
     "Mehrere Bosse passen: {}"},
    {"Could not find boss matching: {}",
     "Aucun boss trouvé pour : {}",
     "Kein Boss gefunden für: {}"},
    {"Objective {} is already done.",
     "L'objectif {} est déjà fait.",
     "Das Ziel {} ist schon erledigt."},
    {"Boss {} is already dead (encounter complete).",
     "{} : ce boss est déjà vaincu.",
     "{}: Dieser Boss ist schon besiegt."},
    {"Boss {} is dead.",
     "{} : ce boss est mort.",
     "{}: Dieser Boss ist tot."},
    {"Your tank {} is not in this instance with you.",
     "Ton tank {} n'est pas dans cette instance avec toi.",
     "Dein Tank {} ist nicht mit dir in dieser Instanz."},
    {"Your bots are all dead. Raise them, or say 'release': they come back to life at the entrance. Then say 'dc on' again.",
     "Tes bots sont tous à terre. Relève-les, ou dis 'release' : ils reviennent à la vie à l'entrée. Redis ensuite 'dc on'.",
     "Deine Bots sind alle tot. Belebe sie wieder oder sag 'release': Dann erwachen sie am Eingang. Sag danach noch einmal 'dc on'."},
    {"Every bot is dead — dungeon clear disabled. Raise them, or say 'release': they come back to life at the entrance. Then type 'dc on' to resume.",
     "Tous les bots sont à terre, Dungeon Clear s'arrête. Relève-les, ou dis 'release' : ils reviennent à la vie à l'entrée. Dis ensuite 'dc on' pour reprendre.",
     "Alle Bots sind tot. Dungeon Clear ist jetzt aus. Belebe sie wieder oder sag 'release': Dann erwachen sie am Eingang. Sag danach 'dc on'."},
    {"Your tank {} is dead: raise them first.",
     "Ton tank {} est à terre : ressuscite-le d'abord.",
     "Dein Tank {} ist tot: Belebe ihn zuerst wieder."},
    {"No tank bot found in your group.",
     "Aucun bot tank dans ton groupe.",
     "Kein Tank-Bot in deiner Gruppe."},
    {"[DC] {}: ready. Stand near it, out of combat, and say \"dc go\" to start it.",
     "[DC] {} : prêt. Place-toi à côté, hors combat, et dis \"dc go\" pour lancer.",
     "[DC] {}: bereit. Stell dich daneben, außerhalb des Kampfes, und sag \"dc go\" zum Starten."},
    {"[DC] {}: DC leaves the rest of this event to you.",
     "[DC] {} : la suite de cet événement est à toi.",
     "[DC] {}: Den Rest vom Event machst du."},
    {"[DC] Go: starting the event.",
     "[DC] C'est parti, je lance l'événement.",
     "[DC] Los, ich starte das Event."},
};

// What stands for each "{}" of `pattern` in `text`, or nothing when the text is another sentence.
inline std::optional<std::vector<std::string_view>> Match(std::string_view pattern, std::string_view text)
{
    std::vector<std::string_view> found;
    std::size_t gap = pattern.find("{}");
    std::string_view const head = pattern.substr(0, gap);
    if (text.substr(0, head.size()) != head)
        return std::nullopt;
    text.remove_prefix(head.size());
    if (gap == std::string_view::npos)
        return text.empty() ? std::optional(found) : std::nullopt;
    while (gap != std::string_view::npos)
    {
        pattern.remove_prefix(gap + 2);
        gap = pattern.find("{}");
        std::string_view const next = pattern.substr(0, gap);
        std::size_t at = std::string_view::npos;
        if (gap == std::string_view::npos)  // the end of the sentence
        {
            if (text.size() >= next.size() && text.substr(text.size() - next.size()) == next)
                at = text.size() - next.size();
        }
        else
            at = text.find(next);
        if (at == std::string_view::npos || at == 0)
            return std::nullopt;
        found.push_back(text.substr(0, at));
        text.remove_prefix(at + next.size());
    }
    return found;
}

// The line in the player's language.
inline std::string In(std::string_view text, int locale)
{
    if (locale != FRENCH && locale != GERMAN)
        return std::string(text);
    for (Line const& line : LINES)
    {
        std::optional<std::vector<std::string_view>> const found = Match(line.english, text);
        if (!found)
            continue;
        std::string_view const other = locale == FRENCH ? line.french : line.german;
        std::string out;
        std::size_t from = 0;
        for (std::string_view const word : *found)
        {
            std::size_t const gap = other.find("{}", from);
            out.append(other.substr(from, gap - from));
            out += In(word, locale);  // "the next boss", or the reason of a pause
            from = gap + 2;
        }
        out.append(other.substr(from));
        return out;
    }
    return std::string(text);
}
}  // namespace DcChatText

#endif
