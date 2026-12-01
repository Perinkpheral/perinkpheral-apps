# Earthquake scenarios

- Shared mocks hold real, cut-down USGS answers from `../fixtures/earthquakes/`.
- The twenty `earthquakes-*` scenarios cover the map, the Nearby and Worldwide lists,
  event pages, older pages, empty data, offline data, missing setup and system notices,
  in English and Russian with Departure and Jersey: 80 pictures.
- Buttons: UP=1, OK=2, DOWN=3, BACK=4.
- The notice scenarios use the isolated fixture application; the production
  application keeps its first load silent.
- After an intended change, regenerate the Earthquakes pictures, look at them, then
  run the whole catalog suite without `--update`.
