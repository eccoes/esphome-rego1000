# Bosch Compress 3500 LWM / Rego 1000 v3.6 / Waveshare

Skrivskyddad övervakning. Aktiva CAN-läsförfrågningar förekommer, men inga styrande entiteter, skrivkommandon eller rumsgivaremulering ingår. Originaldrivrutinen och originalkonfigurationerna är oförändrade.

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
