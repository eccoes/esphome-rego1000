# Bosch Compress 3500 LWM / Rego 1000 v3.6 / Waveshare

Standardkonfigurationen är skrivskyddad övervakning. Aktiva CAN-läsförfrågningar förekommer, men inga styrande entiteter, skrivkommandon eller rumsgivaremulering ingår som standard. Det frivilliga rumsgivarpaketet nedan är separat och skrivskyddat som standard.

## ESPHome

1. Säkerhetskopiera lokal bergvarmepump.yaml. Använd [exempelkonfigurationen](../bosch-3500.example.yaml); behåll enhetsnamnet och befintlig API-nyckel. Kopiera endast mallens poster till lokala secrets.yaml och ersätt platshållarna.
2. Använd ESPHome 2026.11.1 eller senare; CI är låst till 2026.11.1. För testbranch eller fast commit ändras BÅDA ref-fälten i packages och external_components till samma värde. Använd inte substitution i ref. CI bygger från lokalt utcheckade filer.
3. OTA med tomt encryption-block kräver API-nyckeln och krypterad OTA enligt ESPHome-dokumentationen. Kontrollera efter installation loggen "Encryption: required", inte "plaintext accepted". Migrering av äldre firmware hanteras separat.
4. Validera och kompilera, kontrollera Ethernet och Home Assistant på arbetsbänken separat från värmepumpen. Låt behörig värmepumpstekniker utföra och verifiera eventuell intern installation.

## Filstruktur

| Paket | Entiteter | Intervall | Kommentar |
| --- | ---: | --- | --- |
| waveshare.yaml | 0 | – | Hårdvara |
| variables-v3.6.0.yaml | 0 | – | 1793 substitutionsdefinitioner |
| temperatures.yaml | 8 | 10 s | Timeout 30 s |
| heating.yaml | 3 | 10 s | Timeout 30 s |
| additional-heat.yaml | 4 | 60–300 s | Timeout 3 × poll |
| statistics.yaml | 2 | 300 s | Tillskottstimmar |
| operating-status.yaml | 7 | Broadcast | Timeout 90 s, verifiera period |
| hysteresis.yaml | 4 | 30–60 s | Timeout 3 × poll |
| heating-curve.yaml | 17 | 60–300 s | Lokala offset Y1–Y11, ändpunkter |
| hot-water.yaml | 9 | 60 s | Skalning och läge verifieras |
| diagnostics.yaml | 5 | 30–60 s | Råvärden |
| compressor-statistics.yaml | 6 | 30–300 s | 4 råvärden, 2 preliminära timvärden |
| calculated-sensors.yaml | 2 | 10 s | GT8−GT9, GT10−GT11 |
| communication.yaml | 2 | 30 s / löpande | Uptime och kompressorstatus aktuell |
| energy.yaml | 4 | 300 s | Frivilligt experiment, ej standard |
| Totalt | 73 | | 69 standard, 4 frivilliga |

## Datakontrakt

Behandla name, esphome.name, domän, CAN-variabel, enhet och skalning som stabil identitet/datakontrakt. Inga ändringar utan migrationsplan för HA och InfluxDB. Interna id får tillkomma. CI jämför med tests/bosch-entity-contract.json och kontrollerar att samtliga paket ingår samt att inga dubbla register läses. Vid avsiktlig migration måste kontraktet och historikplanen uppdateras uttryckligen.

## Aktualitet och InfluxDB

Numeriska Rego-sensorer använder timeout på tre pollintervall och publicerar NaN efter uteblivet svar. Binära broadcast-sensorer använder 90 s och blir unknown när timeout löper ut. Originalets README rapporterar cirka 20 s mellan broadcast på IVT; bekräfta på Bosch. Innan första svar finns ingen giltig status. Delta T och preliminära drifttimmar använder bara ändliga aktuella ingångsvärden. Inga extra CAN-frågor för templates.

Rego uptime rapporteras var 30 s, Rego CAN data OK är true endast när kompressorns binärsensor har ett giltigt tillstånd (inte samma sak som att kompressorn går). Detta bekräftar inte andra CAN-meddelanden. Vid omstart eller utebliven uptime längre än 90 s, CAN OK false/unknown eller avsaknad av aktuell kompressorstatus klassas kompressordrift som okänd, aldrig avstängd eller på. För efteranalys, markera hela osäkra luckan konservativt från senaste bekräftade intervall; uptime och CAN OK är inte exakta tidsstämplar för enskilda CAN-ramar. Vid återkomst krävs ny giltig status; extrapolera inte över omstart eller avbrott. För varmvatten krävs även separat verifierad aktuell växelventilstatus; CAN OK räcker inte. Ändringsbaserad InfluxDB-loggning kan utelämna unknown: verifiera att uptime, CAN OK och tillstånd efter återanslutning faktiskt sparas. Ingen förändring i analysrepot ingår.

## Verifiering

- Varmvatten: jämför GT3-start mot comfort/economy och råläget; GT8-stop är annan givare. Alla nya temperaturers skalning är preliminär.
- Kompressor: behåll råvärden. Beräknade timmar = råvärde / 3600, antagande tills jämförda med display och observerad drifttid. Negativa råvärden är inte giltiga tider. Originalet dokumenterar sekunder för eltillskott, inte kompressor.
- Signerade värden: originalets parse_data avkodar 1/2/4 byte som int8/int16/int32. Adressavstånd är inte bevis på CAN-svarslängd. Ändra inte generellt; vid verifierad osignerad räknare inför individuellt val i framtida PR.
- Värmekurva: Y1–Y11 är lokala justeringar enligt originalet, inte absoluta börvärden. Y12 tolkas inte. Energifunktioner kan saknas; råvärden är inte kWh eller effekt. Tillskottets verkliga kW kan inte antas från signal eller maxeffekt.
- CI: lokal identitets- och konfigurationskontroll, validering och full kompilering med och utan energipaket. Originalets workflow kvar. CI bevisar kompilering, inte verklig CAN-trafik.
- Praktiskt test efter teknikerinstallation: kontrollera att status är okänd vid uppstart före första ram, att normal drift och identiska återkommande ramar håller status giltig, att uteblivna ramar ger unknown och CAN OK false efter 90 s, att nya ramar återställer status, samt att utebliven uptime eller omstart blir okänd i analysen. Testa också numerisk timeout, delta T och återhämtning. Verifiera med loggar och InfluxDB; inga praktiska testresultat påstås här.

## Lokal webbsida

`communication.yaml` ställer in ESPHome:s webbsida (http://bergvarmepump.local) på version 3 med `local: true`, så att gränssnittet är inbyggt i firmwaren och fungerar utan internet. Entiteterna är grupperade efter paket: Drift, Temperaturer, Värme, Värmekurva, Varmvatten, Rumsgivare, Tillskott, Kompressor, Energi (experiment) och Diagnostik. Varje entitet har `web_server: sorting_group_id` och `sorting_weight` för ordningen inom gruppen. `web_server` i den lokala `bergvarmepump.yaml` (t.ex. `auth`) slås ihop med paketets inställningar. Grupperna påverkar bara webbsidan, inte entiteternas namn eller Home Assistant.

## Valfritt läspaket: v5-probe.yaml

Läser elpatronens tak när kompressorn går (`ADDITIONAL_EFFECT_LIMITATION_COMPRESSOR`, 0,1 kW), max utetemperatur (0,1 °C), fördröjning (min) och användarspärr, samt pumparna G1/G2/G3 på/av och elpatronens utsignal i procent (`TILLSKOTT_UTSIGNAL_UT`, råvärde). Skriver ingenting. Utsignalen var 0 % i originalprojektets korta prov på första steget, men Bosch-displayen visar procent för eltillskott vid kyla; den loggas för att prövas mot elmätaren när elpatronen går (bara under +1 °C ute). `ADDITIONAL_SIGNAL raw` i `energy.yaml` jämförs samtidigt. Elpatronens steg läses inte: enligt originalprojektets mätning är stegreläer och utsignal alltid 0, så på/av tas från `Additional heat` och effekten från elmätarens steg (3 kW per steg).

Provat på Bosch 3500 och borttaget: kompressorström (`HW_COMPRESSOR_CURRENT`) och frekvens gav 0 under kompressordrift, pumphastigheterna (`HW_PUMP_G2/G3_ANALOG`) gav 0 trots att pumparna gick.

## Tillval: ändra värmekurvan (heating-curve-control.yaml)

`packages/bosch-3500/heating-curve-control.yaml` skriver pumpens egen värmekurva och ingår inte i standardkonfigurationen. Det kräver `heating-curve.yaml` (läspaketet, som är oförändrat utöver det interna id:t `curve_dut`). Modellen och registren är desamma som i rotfilen `heating-curve.yaml`, verifierad mot display och `HEATING_CURVE_VALUE` på v3.6: 11 punkter jämnt fördelade från DUT till +20 °C, en baslinje mellan ändpunkterna och en lokal offset Y1–Y11 per punkt. Endast `*_LOCAL`; `*_GLOBAL` hör till extra shuntkretsar.

- `Curve left (+20 °C) (set)`, `Curve right (DUT) (set)`: ändpunkterna (10–50 °C resp. 20–80 °C). Flyttar hela baslinjen och därmed alla punkter.
- `Curve parallel offset (set)`: parallellförskjutning ±10 K.
- `Heating curve point 01 (+20 °C)` … `Heating curve point 11 (DUT)`: framledningstemperatur per punkt, 10–70 °C. Skriver punktens offset så att punkten hamnar på värdet; övriga punkter påverkas inte. Skrivs inte om DUT eller ändpunkterna är okända.
- Allt skrivs en gång vid manuell ändring. Läsentiteterna i `heating-curve.yaml` uppdateras vid nästa poll (upp till 5 min); `(set)`-entiteterna läses tillbaka direkt.
- Anteckna displayens värden innan första ändringen. Pumpens egna gränser (max/min framledning) gäller fortfarande.

Kortet `heating-curve-card.yaml` (plotly-graph-card via HACS) ritar kurvan, aktuellt kurvvärde och börvärde med rumspåverkan. Det fungerar med enbart läspaketet. Redigering, exempel:

```yaml
type: entities
title: Värmekurva
entities:
  - number.bergvarmepump_heating_curve_point_01_20_degc
  - number.bergvarmepump_heating_curve_point_02
  - number.bergvarmepump_heating_curve_point_03
  - number.bergvarmepump_heating_curve_point_04
  - number.bergvarmepump_heating_curve_point_05
  - number.bergvarmepump_heating_curve_point_06
  - number.bergvarmepump_heating_curve_point_07
  - number.bergvarmepump_heating_curve_point_08
  - number.bergvarmepump_heating_curve_point_09
  - number.bergvarmepump_heating_curve_point_10
  - number.bergvarmepump_heating_curve_point_11_dut
  - number.bergvarmepump_curve_parallel_offset_set
  - number.bergvarmepump_curve_left_20_degc_set
  - number.bergvarmepump_curve_right_dut_set
```

Utetemperaturen för punkt NN är DUT + (11 − NN) × (20 − DUT) / 10; med DUT −30 °C är 01 = +20, 06 = −5 och 11 = −30 °C.

## Experimentellt tillval: två redundanta rumsgivare

`packages/bosch-3500/room-control.yaml` ingår inte i standardkonfigurationen. Två olika ESPHome-sensor-ID:n behövs, definierade lokalt; paketet väljer inte sensorhårdvara eller anslutningssätt. I den lokala konfigurationen kan substitutionerna `bosch_room_primary_id` och `bosch_room_backup_id` ange befintliga ID:n. `bosch_room_mode` är `primary` (standard i paketet: primär i första hand, reserv annars) eller `average`. Exempel med Home Assistant-sensorer finns överst i paketet. `bosch_room_enable_writes` är **false** som standard: inga emulerade ramar, register- eller börvärdesskrivningar sker i observationsläget. Behåll standardläget tills en fackkunnig har verifierat protokoll, register och reservdrift på den faktiska Bosch-pumpen. Inte en färdig driftsättning.

- Home Assistant-sensorer levererar bara vid ändring. Standardgränserna är därför satta för det: timeout 60 min, och en givare är giltig igen från första nya mätvärdet. `unavailable`/`unknown` från Home Assistant (t.ex. under en omstart av Home Assistant) räknas som uteblivet värde, inte som felvärde: senaste giltiga värde används tills timeout, precis som när API-anslutningen är nere. Annars tappade pumpen rumsgivaren vid varje omstart och fick vänta tills givaren ändrades nästa gång. Ändras en givare glesare än en gång i timmen räknas den som saknad. Använd inte en syntetisk heartbeat som återpublicerar ett gammalt värde. Lokalt samplade givare kan använda kortare gränser (t.ex. 180 s / 5 mätningar / 120 s).
- Temperaturgränser 5–35 °C och max förändring 2 °C/min (minsta tolerans 0,5 °C). Med två giltiga källor används primär eller medel. Med en giltig källa används den. Stor skillnad (>1,5 K) varnar men identifierar inte vilken givare som är fel.
- **Reserv `neutral_setpoint` (standard):** utan giltig givare skickas pumpens aktiva rumsbörvärde (`ROOM_SETPOINT_TEMP`, annars basbörvärdet) som rumstemperatur. Rumsavvikelsen och rumspåverkan blir 0, pumpen går på utomhuskurvan utan rumsgivarlarm, och inget register skrivs. `Room sensor neutral fallback sending` visar när det sker. Att påverkan blir exakt 0 förutsätter proportionell rumspåverkan: verifiera att `Heating setpoint` minus `Curve value (calculated)` blir ≈ 0 i reservläge.
- **Reserv `disable_acknowledgement` (tillval):** inga emulerade temperaturvärden sänds. Felet måste ha varat `fault_delay` (10 min, uppstart inräknad) innan styrenheten försöker avaktivera `GT5_KVITTERAD`, och bara om ett färskt svar visar att den är aktiv. Vid återhämtning får den återaktivera endast efter en bekräftad automatisk avaktivering i samma driftsession och lyckad sändning av aktuell temperatur/dial. Skrivning sker inte om status är okänd, och högst tre försök per begärt tillstånd (30 s mellan försök). CAN-driveracceptans är inte ett bevis på att Bosch mottagit eller tillämpat ramarna. Avläsning efter skrivning krävs.
- Manuell avaktivering medan fungerande givare finns respekteras. Vid omstart glöms avsiktligt automatisk återaktiveringsrätt: om pumpen är avkvitterad krävs manuell aktivering efter verifiering. En manuell avaktivering medan pumpen redan är automatiskt avkvitterad går inte att särskilja. Avaktivera skrivläget om automatiken ska tas ur drift.
- GT5_KVITTERAD (0x02BD), GT5_ANSLUTEN (0x02B7), GT5_STATUS (0x02BE), GT5_TEMP (0x02BF), ROOM_INFLUENCE_CONST (0x0828) och ROOM_SETPOINT_BASE_TEMP (0x0859) finns i v3.6.0-listan. GT5-kvittering 0/1, skrivbarhet, rumstemperaturskalning, emuleringsramarnas nyttolast och eventuell larmpåverkan är inte verifierade på Bosch-enheten av detta projekt. Emuleringen återanvänder originalets ramar men kräver 2-byte svar för börvärdet. ROOM_INFLUENCE_CONST ändras aldrig automatiskt.
- Pumpen använder rumsgivaren först när den är kvitterad (`GT5_KVITTERAD` = 1), på displayen eller med knappen `Acknowledge room sensor`. Knappen skriver bara när skrivning är aktiverad och temperaturramar har skickats de senaste 30 s. Innan dess visar pumpen `0xDEAD` för GT5 (−853,1 °C), som filtreras bort som otillgängligt. Ordning: aktivera skrivning → kontrollera `Room sensor CAN transmission recent` → kvittera → kontrollera att `Room sensor temperature (GT5)` följer givaren.
- Rumspåverkan: `Indoor room control` (termostaten) ställer rumsbörvärdet. Hur mycket rummet påverkar (`ROOM_INFLUENCE_CONST`) kan ställas från Home Assistant med det separata paketet `room-influence-control.yaml` (`Room sensor influence (set)`, 0,0–10,0 i tiondelar som på displayen, verifierat: rå 50 = 5,0). 0 = ingen rumspåverkan. Värdet skrivs bara när det ändras manuellt.
- Varmvatten: det separata paketet `hot-water-control.yaml` innehåller det installationsmanualen låter kunden ändra (meny 2): Komfort/Ekonomi (2.2, rå 0 = Komfort, verifierat), extra varmvattenperiod 0–48 h (2.3.1) och extra varmvatten stopptemperatur 50–65 °C (2.3.2, skalning 0,1 °C antagen). Start- och stopptemperaturerna för Komfort/Ekonomi (T3/T8) har ingen meny i manualen och skrivs därför inte. Skrivs bara vid manuell ändring.
- `api: reboot_timeout: 0s` krävs (finns i exempelkonfigurationen och kontrolleras av CI). ESPHome:s standard startar om ESP:n var 15:e minut utan Home Assistant, och varje omstart avbryter rumsgivarramarna till pumpen. Med 0s fortsätter ESP:n: köksgivarens sista värde används i upp till 60 min, därefter neutral reserv tills Home Assistant är tillbaka.
- Diagnostik: giltighet för båda källorna, uppdateringsålder, effektiv temperatur, aktiv källa, skillnad, kvitterings-readback, CAN-sändningsstatus och retry-exhausted. `Indoor sensor fallback active` betyder att inga källor är giltiga, inte att pumpens verkliga reglerläge har verifierats. Kontrollera readback och pumpens display.
- Vid fullständigt bortfall av ESP32 eller CAN kan ESP32 inte skriva en avaktivering. Pumpens eget givarfelsbeteende och värmekurva måste verifieras separat av fackkunnig. Undvik att ta rumsgivarstyrningen i drift innan dessa tester är klara.
- I observationsläget återställs termostatens börvärde i Home Assistant om någon försöker ändra det.
- CI har separat observationsbygge med två oanslutna template-ID:n och värdtest för policy. Testa verklig oförändrad mätning, båda felordningarna, orimliga mätningar, timeout, återgång, avvisad skrivning, manuell avaktivering, omstart och kommunikationsbortfall före drift.
