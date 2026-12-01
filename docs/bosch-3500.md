# Bosch Compress 3500 LWM / Rego 1000 v3.6 / Waveshare

Denna separata konfiguration bygger på användarens befintliga ESPHome-konfiguration och originalprojektets Rego 1000-drivrutin. Originalfilerna finns kvar oförändrade.

## Installationsförberedelser i ESPHome

1. Säkerhetskopiera befintlig bergvarmepump.yaml lokalt. Kopiera innehållet från [bosch-3500.example.yaml](../bosch-3500.example.yaml) till den befintliga enhetens YAML (behåll filnamnet och enhetsnamnet).
2. Lägg posterna från [secrets.bosch.example.yaml](../secrets.bosch.example.yaml) i den lokala secrets.yaml och ersätt platshållarna. Återanvänd befintlig API-nyckel om enheten redan är integrerad. Publicera aldrig nycklar eller lösenord.
3. Före merge, använd ref: refactor/bosch-3500-packages under packages för att validera denna PR. Efter merge används main. Komponenten använder fortfarande main (originalkoden är oförändrad).
4. Kör ESPHome Validate och därefter kompilering separat från värmepumpen. Vid en redan driftsatt enhet utan OTA-lösenord kräver lösenordsbytet en separat säker migrering eller ny USB-installation på arbetsbänken; ändra inte lösenordet och anta att vanlig OTA automatiskt fungerar.
5. Kontrollera Ethernet och Home Assistant på arbetsbänken. Låt behörig värmepumpstekniker utföra och verifiera eventuell intern anslutning, isolation och terminering.

## Filstruktur

| Paket | Innehåll |
| --- | --- |
| waveshare.yaml | ESP32-S3, Ethernet, CAN och logger |
| variables-v3.6.0.yaml | 1793 substitutionsdefinitioner inklusive CAN-suffix |
| temperatures.yaml | 8 temperaturer |
| heating.yaml | 3 bör-, start- och stoppvärden |
| additional-heat.yaml | 4 diagnostiska värden för eltillskott |
| statistics.yaml | 2 drifttidsräknare för eltillskott |
| operating-status.yaml | 7 binära statusar |

17 numeriska sensorer och 7 binära sensorer har samma namn och konfiguration som tidigare. Samtliga refererade substitutionsvariabler finns i v3.6-listan. Drifttidsräknarnas skalning är bevarad men måste verifieras mot pumpen. Enhetsnamnet är oförändrat. Inga styrande number/switch/climate-entiteter ingår. Sensorerna gör aktiva läsförfrågningar; detta är inte ett rent passivt CAN-läge. Konfigurationen ändrar inte pumpens inställningar.

## Teststatus och vidare arbete

Den modulära strukturen och referenserna har kontrollerats statiskt; full ESPHome-kompilering och praktisk verifiering återstår. Kontrollera att mätvärden motsvarar pumpens display och att äldre entitets-ID:n återanvänds innan gamla sensorer tas bort. Lägg framtida read-only-paket för hysteres, värmekurva, energi och externa givare separat. Använd inte originalets skrivbara konfigurationspaket utan en separat säkerhets- och kompatibilitetsgranskning. För reproducerbara versioner kan ref senare låsas till en verifierad commit.
