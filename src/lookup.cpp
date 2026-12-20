#include "lookup.h"

struct CodeName { const char* code; const char* name; };

// Common ICAO airline designators. Used when the online lookup is off or
// has no data. Add your local carriers here.
static const CodeName AIRLINES[] = {
  {"AAL", "American Airlines"}, {"AAR", "Asiana Airlines"}, {"AAY", "Allegiant Air"},
  {"ABY", "Air Arabia"}, {"ACA", "Air Canada"}, {"AEA", "Air Europa"},
  {"AEE", "Aegean Airlines"}, {"AFL", "Aeroflot"}, {"AFR", "Air France"},
  {"AIC", "Air India"}, {"ALK", "SriLankan Airlines"}, {"AMX", "Aeromexico"},
  {"ANA", "All Nippon Airways"}, {"ANZ", "Air New Zealand"}, {"ARG", "Aerolineas Argentinas"},
  {"ASA", "Alaska Airlines"}, {"ASH", "Mesa Airlines"}, {"AUA", "Austrian Airlines"},
  {"AVA", "Avianca"}, {"AXM", "AirAsia"}, {"AZU", "Azul"},
  {"BAW", "British Airways"}, {"BCS", "DHL (EAT Leipzig)"}, {"BEL", "Brussels Airlines"},
  {"BTI", "airBaltic"}, {"CAL", "China Airlines"}, {"CCA", "Air China"},
  {"CES", "China Eastern"}, {"CFG", "Condor"}, {"CHH", "Hainan Airlines"},
  {"CLX", "Cargolux"}, {"CMP", "Copa Airlines"}, {"CPA", "Cathay Pacific"},
  {"CPZ", "Compass Airlines"}, {"CSA", "Czech Airlines"}, {"CSN", "China Southern"},
  {"CXA", "Xiamen Airlines"}, {"DAL", "Delta Air Lines"}, {"DHK", "DHL Air UK"},
  {"DLH", "Lufthansa"}, {"EDV", "Endeavor Air"}, {"EIN", "Aer Lingus"},
  {"EJA", "NetJets"}, {"ELY", "El Al"}, {"ENY", "Envoy Air"},
  {"ETD", "Etihad Airways"}, {"ETH", "Ethiopian Airlines"}, {"EVA", "EVA Air"},
  {"EWG", "Eurowings"}, {"EXS", "Jet2"}, {"EZS", "easyJet Switzerland"},
  {"EJU", "easyJet Europe"}, {"EZY", "easyJet"}, {"FDB", "flydubai"},
  {"FDX", "FedEx"}, {"FFT", "Frontier Airlines"}, {"FIN", "Finnair"},
  {"FLE", "Flair Airlines"}, {"GFA", "Gulf Air"}, {"GIA", "Garuda Indonesia"},
  {"GJS", "GoJet Airlines"}, {"GLO", "Gol"}, {"GTI", "Atlas Air"},
  {"HAL", "Hawaiian Airlines"}, {"HVN", "Vietnam Airlines"}, {"IBE", "Iberia"},
  {"ICE", "Icelandair"}, {"IGO", "IndiGo"}, {"ITY", "ITA Airways"},
  {"JAL", "Japan Airlines"}, {"JBU", "JetBlue"}, {"JIA", "PSA Airlines"},
  {"JST", "Jetstar"}, {"JZA", "Jazz Aviation"}, {"KAC", "Kuwait Airways"},
  {"KAL", "Korean Air"}, {"KLM", "KLM"}, {"KQA", "Kenya Airways"},
  {"KZR", "Air Astana"}, {"LAN", "LATAM Airlines"}, {"LOG", "Loganair"},
  {"LOT", "LOT Polish Airlines"}, {"LXJ", "Flexjet"}, {"MAS", "Malaysia Airlines"},
  {"MSR", "EgyptAir"}, {"NAX", "Norwegian"}, {"NJE", "NetJets Europe"},
  {"NKS", "Spirit Airlines"}, {"NOZ", "Norwegian"}, {"NSZ", "Norwegian"},
  {"OMA", "Oman Air"}, {"PAL", "Philippine Airlines"}, {"PGT", "Pegasus Airlines"},
  {"PIA", "Pakistan Intl Airlines"}, {"POE", "Porter Airlines"}, {"QFA", "Qantas"},
  {"QTR", "Qatar Airways"}, {"QXE", "Horizon Air"}, {"RAM", "Royal Air Maroc"},
  {"RJA", "Royal Jordanian"}, {"ROU", "Air Canada Rouge"}, {"RPA", "Republic Airways"},
  {"RYR", "Ryanair"}, {"RUK", "Ryanair UK"}, {"SAA", "South African Airways"},
  {"SAS", "SAS"}, {"SCX", "Sun Country"}, {"SHT", "British Airways Shuttle"},
  {"SIA", "Singapore Airlines"}, {"SKW", "SkyWest"}, {"SVA", "Saudia"},
  {"SWA", "Southwest Airlines"}, {"SWR", "Swiss"}, {"SXS", "SunExpress"},
  {"TAM", "LATAM Brasil"}, {"TAP", "TAP Air Portugal"}, {"THA", "Thai Airways"},
  {"THY", "Turkish Airlines"}, {"TOM", "TUI Airways"}, {"TRA", "Transavia"},
  {"TSC", "Air Transat"}, {"TUI", "TUIfly"}, {"TVF", "Transavia France"},
  {"UAE", "Emirates"}, {"UAL", "United Airlines"}, {"UPS", "UPS Airlines"},
  {"UZB", "Uzbekistan Airways"}, {"VIR", "Virgin Atlantic"}, {"VIV", "VivaAerobus"},
  {"VJC", "VietJet Air"}, {"VLG", "Vueling"}, {"VOI", "Volaris"},
  {"VOZ", "Virgin Australia"}, {"WJA", "WestJet"}, {"WUK", "Wizz Air UK"},
  {"WZZ", "Wizz Air"}, {"ABX", "ABX Air"}, {"BOX", "AeroLogic"},
  {"GEC", "Lufthansa Cargo"}, {"CKS", "Kalitta Air"}, {"AZG", "Silk Way West"},
};

// Common ICAO type designators.
static const CodeName TYPES[] = {
  {"A19N", "Airbus A319neo"}, {"A20N", "Airbus A320neo"}, {"A21N", "Airbus A321neo"},
  {"A306", "Airbus A300-600"}, {"A310", "Airbus A310"}, {"A318", "Airbus A318"},
  {"A319", "Airbus A319"}, {"A320", "Airbus A320"}, {"A321", "Airbus A321"},
  {"A332", "Airbus A330-200"}, {"A333", "Airbus A330-300"}, {"A338", "Airbus A330-800neo"},
  {"A339", "Airbus A330-900neo"}, {"A343", "Airbus A340-300"}, {"A346", "Airbus A340-600"},
  {"A359", "Airbus A350-900"}, {"A35K", "Airbus A350-1000"}, {"A388", "Airbus A380"},
  {"A400", "Airbus A400M Atlas"}, {"BCS1", "Airbus A220-100"}, {"BCS3", "Airbus A220-300"},
  {"B712", "Boeing 717"}, {"B733", "Boeing 737-300"}, {"B734", "Boeing 737-400"},
  {"B735", "Boeing 737-500"}, {"B736", "Boeing 737-600"}, {"B737", "Boeing 737-700"},
  {"B738", "Boeing 737-800"}, {"B739", "Boeing 737-900"}, {"B37M", "Boeing 737 MAX 7"},
  {"B38M", "Boeing 737 MAX 8"}, {"B39M", "Boeing 737 MAX 9"}, {"B3XM", "Boeing 737 MAX 10"},
  {"B744", "Boeing 747-400"}, {"B748", "Boeing 747-8"}, {"B752", "Boeing 757-200"},
  {"B753", "Boeing 757-300"}, {"B762", "Boeing 767-200"}, {"B763", "Boeing 767-300"},
  {"B764", "Boeing 767-400"}, {"B772", "Boeing 777-200"}, {"B773", "Boeing 777-300"},
  {"B77L", "Boeing 777-200LR"}, {"B77W", "Boeing 777-300ER"}, {"B778", "Boeing 777-8"},
  {"B779", "Boeing 777-9"}, {"B788", "Boeing 787-8"}, {"B789", "Boeing 787-9"},
  {"B78X", "Boeing 787-10"}, {"MD11", "McDonnell Douglas MD-11"}, {"DC10", "McDonnell Douglas DC-10"},
  {"E135", "Embraer ERJ-135"}, {"E145", "Embraer ERJ-145"}, {"E170", "Embraer E170"},
  {"E75L", "Embraer E175"}, {"E75S", "Embraer E175"}, {"E190", "Embraer E190"},
  {"E195", "Embraer E195"}, {"E290", "Embraer E190-E2"}, {"E295", "Embraer E195-E2"},
  {"CRJ2", "Bombardier CRJ200"}, {"CRJ7", "Bombardier CRJ700"}, {"CRJ9", "Bombardier CRJ900"},
  {"CRJX", "Bombardier CRJ1000"}, {"AT43", "ATR 42-300"}, {"AT45", "ATR 42-500"},
  {"AT46", "ATR 42-600"}, {"AT72", "ATR 72"}, {"AT75", "ATR 72-500"},
  {"AT76", "ATR 72-600"}, {"DH8A", "Dash 8-100"}, {"DH8C", "Dash 8-300"},
  {"DH8D", "Dash 8 Q400"}, {"SF34", "Saab 340"}, {"SB20", "Saab 2000"},
  {"B190", "Beech 1900"}, {"SU95", "Sukhoi Superjet 100"}, {"C919", "COMAC C919"},
  {"A124", "Antonov An-124"}, {"C130", "Lockheed C-130 Hercules"}, {"C30J", "Lockheed C-130J"},
  {"C17", "Boeing C-17 Globemaster"}, {"K35R", "Boeing KC-135"},
  {"C152", "Cessna 152"}, {"C172", "Cessna 172"}, {"C182", "Cessna 182"},
  {"C208", "Cessna Caravan"}, {"C25A", "Cessna Citation CJ2"}, {"C510", "Cessna Citation Mustang"},
  {"C525", "Cessna CitationJet"}, {"C56X", "Cessna Citation Excel"}, {"C68A", "Cessna Citation Latitude"},
  {"C700", "Cessna Citation Longitude"}, {"P28A", "Piper Cherokee"}, {"PA34", "Piper Seneca"},
  {"SR20", "Cirrus SR20"}, {"SR22", "Cirrus SR22"}, {"DA40", "Diamond DA40"},
  {"DA42", "Diamond DA42"}, {"PC12", "Pilatus PC-12"}, {"PC24", "Pilatus PC-24"},
  {"BE20", "Beech King Air 200"}, {"B350", "Beech King Air 350"}, {"BE58", "Beech Baron"},
  {"CL35", "Challenger 350"}, {"CL60", "Challenger 600"}, {"GLF4", "Gulfstream IV"},
  {"GLF5", "Gulfstream V"}, {"GLF6", "Gulfstream G650"}, {"GLEX", "Bombardier Global Express"},
  {"GL5T", "Bombardier Global 5000"}, {"GL7T", "Bombardier Global 7500"}, {"F2TH", "Dassault Falcon 2000"},
  {"FA7X", "Dassault Falcon 7X"}, {"FA8X", "Dassault Falcon 8X"}, {"E55P", "Embraer Phenom 300"},
  {"E50P", "Embraer Phenom 100"}, {"LJ45", "Learjet 45"}, {"LJ60", "Learjet 60"},
  {"H25B", "Hawker 800"}, {"EC35", "Airbus H135"}, {"EC45", "Airbus H145"},
  {"EC30", "Airbus H130"}, {"EC55", "Airbus H155"}, {"AS50", "Airbus AS350"},
  {"A139", "Leonardo AW139"}, {"A169", "Leonardo AW169"}, {"A109", "Leonardo AW109"},
  {"R44", "Robinson R44"}, {"R22", "Robinson R22"}, {"B06", "Bell 206"},
  {"B407", "Bell 407"}, {"S76", "Sikorsky S-76"}, {"S92", "Sikorsky S-92"},
  {"H60", "Sikorsky H-60 Black Hawk"}, {"EUFI", "Eurofighter Typhoon"}, {"F35", "Lockheed F-35"},
  {"F16", "General Dynamics F-16"}, {"GLID", "Glider"}, {"BALL", "Balloon"},
  {"ULAC", "Ultralight"}, {"GYRO", "Gyrocopter"}, {"SERV", "Ground service vehicle"},
  {"GRND", "Ground vehicle"}, {"TWR", "Tower / fixed beacon"},
};

static const char* findCode(const CodeName* table, size_t n, const char* code) {
  if (!code || !*code) return nullptr;
  for (size_t i = 0; i < n; i++)
    if (!strcasecmp(table[i].code, code)) return table[i].name;
  return nullptr;
}

bool isAirlineCallsign(const char* cs) {
  if (!cs) return false;
  size_t l = strlen(cs);
  if (l < 4 || l > 8) return false;
  for (int i = 0; i < 3; i++)
    if (!isalpha((unsigned char)cs[i])) return false;
  return isdigit((unsigned char)cs[3]);
}

const char* airlineByCallsign(const char* cs) {
  if (!isAirlineCallsign(cs)) return nullptr;
  char code[4] = {cs[0], cs[1], cs[2], 0};
  return findCode(AIRLINES, sizeof(AIRLINES) / sizeof(AIRLINES[0]), code);
}

const char* typeName(const char* icaoType) {
  return findCode(TYPES, sizeof(TYPES) / sizeof(TYPES[0]), icaoType);
}

// U+00C0..U+00FF and U+0100..U+017F folded to ASCII
static const char LATIN1[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPsaaaaaaaceeeeiiiidnooooo/ouuuuypy";
static const char LATINA[] =
    "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiIiJjJjKkkLlLlLlL"
    "lLlNnNnNnnNnOoOoOoOoRrRrRrSsSsSsSsTtTtTtUuUuUuUuUuUuWwYyYZzZzZzs";

void asciiCopy(char* dst, const char* src, size_t n) {
  if (!n) return;
  size_t o = 0;
  const unsigned char* s = (const unsigned char*)(src ? src : "");
  while (*s && o + 1 < n) {
    unsigned char c = *s;
    if (c < 0x80) {
      dst[o++] = (c < 0x20) ? ' ' : c;
      s++;
    } else if ((c & 0xE0) == 0xC0 && s[1]) {
      uint16_t cp = ((c & 0x1F) << 6) | (s[1] & 0x3F);
      char r = '?';
      if (cp >= 0xC0 && cp <= 0xFF) r = LATIN1[cp - 0xC0];
      else if (cp >= 0x100 && cp <= 0x17F) r = LATINA[cp - 0x100];
      dst[o++] = r;
      s += 2;
    } else {
      // 3/4-byte sequence: skip it, emit a dash for punctuation-like chars
      int len = (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 1;
      while (len-- && *s) s++;
      dst[o++] = '-';
    }
  }
  dst[o] = 0;
}
