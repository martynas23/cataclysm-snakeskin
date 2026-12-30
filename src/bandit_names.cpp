/* bandit_names.cpp
 *
 * Snakeskin: what bandits are called.  Names of the Caucasus, by people, so a
 * first name goes with a surname of its own.  Mostly from the Caucasian lists
 * on behindthename.com, spelled with plain letters the game can draw.
 */

#include "history.h"
#include "rng.h"
#include <string>
#include <cstring>

namespace {
// Chechen, Dagestani, Ossetian, Ingush, Circassian, Abkhaz
const char* NORTH_MEN[] = {
  "Abdurakhman", "Adlan", "Ahmad", "Akhmad", "Akhmed", "Alan", "Ali", "Alikhan", "Alim",
  "Amirkhan", "Anzor", "Arbi", "Arsen", "Aslan", "Aslanbek", "Batraz", "Beslan", "Bislan",
  "Dukvakha", "Dzhabrail", "Dzhamal", "Dzhokhar", "Gadzhi", "Ibragim", "Ibrahim", "Ilyas",
  "Inal", "Isa", "Islam", "Islambek", "Ismail", "Kazbek", "Khalid", "Khamzat", "Khanpasha",
  "Khasan", "Lecha", "Magomed", "Magomedkhan", "Magomet", "Mahammad", "Makhamat", "Makhmud",
  "Mayrbek", "Mokhmad", "Movsar", "Muhamad", "Muhamadkhan", "Muhammad", "Mukhammad", "Mukhmad",
  "Murad", "Musa", "Nurmagomed", "Nurmuhamad", "Ramazan", "Ramzan", "Rasul", "Rizvan", "Ruslan",
  "Said", "Salambek", "Shamil", "Soslan", "Sultan", "Tamerlan", "Taymuraz", "Temirlan", "Timur",
  "Turpal", "Umar", "Urimat", "Vakha", "Yusup", "Zaur", "Zaurbek", "Zelimkhan"
};
const char* NORTH_WOMEN[] = {
  "Aishat", "Amina", "Aminat", "Aset", "Dzerassa", "Elina", "Fariza", "Fatima", "Heda",
  "Indira", "Khava", "Kheda", "Larisa", "Luiza", "Madina", "Madinat", "Malika", "Markha",
  "Milana", "Nafiset", "Naida", "Patimat", "Petimat", "Raisa", "Rukiyat", "Satsita", "Seda",
  "Tamila", "Zaira", "Zalina", "Zarema", "Zulai"
};
const char* NORTH_SURNAMES[] = {
  "Abaev", "Abakarov", "Abdulaliev", "Abdulatipov", "Abdulayev", "Abdulazizov", "Abdulkerimov",
  "Abdurakhmanov", "Abdurashidov", "Abubakarov", "Abuev", "Adleiba", "Agrba", "Aguzarov",
  "Ahaspha", "Akhadov", "Akhba", "Akhedzhak", "Akhedzhakov", "Akhmadov", "Akhmatov",
  "Akhmetyev", "Akhokhov", "Albogachiev", "Alborov", "Alborty", "Alibekov", "Alimkhanov",
  "Alimsultanov", "Alisultanov", "Aliyev", "Alkadari", "Amirbekov", "Andiyev", "Ankalaev",
  "Anzorov", "Ardzinba", "Aristava", "Arsamerzaev", "Arsanukaev", "Arsba", "Arshba",
  "Arslanbekov", "Arslanov", "Asaba", "Ashkatsao", "Ashuba", "Aslanbekov", "Aushev", "Avidzba",
  "Aydamirov", "Aysanov", "Aysayev", "Aysultanov", "Ayubov", "Azimov", "Azizov", "Bagomedov",
  "Barayev", "Barcho", "Basayev", "Bashtaev", "Basi", "Batyrgaziev", "Batyrov", "Baysangurov",
  "Bazaev", "Bazzaty", "Bekov", "Bektemirov", "Belozoghlu", "Bestaev", "Bestauty", "Beterbekov",
  "Beterbiev", "Beterbiyev", "Betrozov", "Bganba", "Bibilov", "Bibylty", "Bisultanov",
  "Bitarov", "Bitarty", "Biyarslanov", "Bombi", "Britaev", "Bulguchev", "Butaev", "Chalayev",
  "Chechen", "Chechenov", "Chechensky", "Chelokhsaev", "Chemso", "Cherchesov", "Cherkesov",
  "Chichigov", "Chimaev", "Chukho", "Cureklibatur", "Dadashev", "Dadashov", "Daudov", "Dautia",
  "Delimkhanov", "Dokshokov", "Dudaev", "Dudagheran", "Dudarov", "Dudayev", "Dzadtiaty",
  "Dzagoev", "Dzarakhov", "Dzhabrailov", "Dzhafarov", "Dzhamalov", "Dzhanaev", "Dzhantemirov",
  "Dzharimov", "Dzhatazh", "Dzhatiyev", "Dzhigurda", "Dzhioev", "Dzhioty", "Dzhokharov",
  "Dzhopua", "Dzugaev", "Dzybov", "Eldarov", "Elmurzaev", "Emirov", "Evloev", "Gabaraev",
  "Gabaraty", "Gabulov", "Gadzhibalayev", "Gadzhiev", "Gadzhilayev", "Gadzhimetov",
  "Gadzhimuradov", "Gagulia", "Gaguliya", "Galayev", "Gamidov", "Gamzatov", "Gandaloev",
  "Gassiev", "Gassity", "Gaydarbekov", "Gazaev", "Gazdanov", "Gazdanty", "Gazdiev", "Gaziyev",
  "Geremeyev", "Getagazov", "Ghoandaloy", "Gitsba", "Gogiev", "Guablia", "Guchetl",
  "Hazhimuradov", "Ibragimbekov", "Idigov", "Idrisov", "Ilyasov", "Imavov", "Isaev", "Islamov",
  "Israpilov", "Ivanba", "Jaimoukha", "Jamoukha", "Jusufov", "Kabaloyev", "Kadimov", "Kambolov",
  "Kamilov", "Kanokov", "Kapba", "Karaev", "Karatov", "Kardanov", "Karmokov", "Kaslandzia",
  "Kazmakhov", "Kebekov", "Keligov", "Khachukaev", "Khadikov", "Khadisov", "Khajimba",
  "Khalidov", "Khamadov", "Khamidov", "Khamitsayev", "Khamukov", "Khanakayev", "Khangin",
  "Khangoshvili", "Khanmagomedov", "Kharazia", "Kharebaty", "Kharebov", "Khasanov",
  "Khasbulatov", "Khashba", "Khataev", "Khaybulaev", "Khinchagov", "Khizriev", "Khugaev",
  "Khuygaty", "Khuzhokov", "Kilba", "Kodzoev", "Kokoev", "Kokov", "Kortava", "Kubrava",
  "Kudayev", "Kudzh", "Kuliyev", "Kumekhov", "Kuramagomedov", "Kurbanov", "Kushkhov",
  "Kvarchia", "Kvitsinia", "Kwuakwua", "Labakhua", "Labazanov", "Lakerbaia", "Lakoba", "Laliev",
  "Lhostan", "Limaf", "Lolokhoev", "Machukayev", "Magatayev", "Magomadov", "Magomedaliev",
  "Magomedkhanov", "Mahammadov", "Majidov", "Makhachev", "Makhmadov", "Makhov", "Malachiyev",
  "Malbakhov", "Malsagov", "Mamilov", "Mamkhagh", "Mamkhegov", "Marzoyev", "Maskhadan",
  "Maskhadov", "Mayrbekov", "Medzhidov", "Mehamedov", "Melikov", "Mikaia", "Mirzamagomedov",
  "Muhamadov", "Muradov", "Murtazaliev", "Murtuzov", "Musayev", "Muslimov", "Nalgiyev", "Napso",
  "Naptsok", "Nash", "Nashkho", "Natkho", "Natok", "Nayfonov", "Nibo", "Nurmagomedov",
  "Nurmuhamadov", "Omarov", "Osmanov", "Otarsultanov", "Oumalatov", "Ozdoev", "Ozgan", "Pak",
  "Panesh", "Paskhaev", "Pliev", "Rabadanov", "Ramazanov", "Rasulov", "Rogulin", "Ruslanov",
  "Sabekiapha", "Sadulaev", "Sagaipov", "Saidov", "Sakaniapha", "Salakaya", "Salamov",
  "Salmanov", "Samadov", "Samedov", "Saritov", "Shamkhalov", "Shanavazov", "Shapiev", "Shenkao",
  "Shishani", "Shogenov", "Shovkhalov", "Soltakhanov", "Stash", "Tabolov", "Tagirbekov",
  "Tagirov", "Taov", "Tarba", "Tatarshao", "Taymaskhanov", "Taysumov", "Tedeev", "Temirkhanov",
  "Thaicakapha", "Tkhakushinov", "Tlebzu", "Tlisov", "Tlostanov", "Tmenaty", "Tmenov",
  "Torshkhoev", "Tovsultanov", "Tsagaraev", "Tsagolov", "Tsakayev", "Tsarnaev", "Tsechoev",
  "Tsechoy", "Tsgoyev", "Tsikunib", "Tsoroev", "Tsugba", "Tuguz", "Tumgoev", "Umarov",
  "Usmanov", "Uzdenov", "Uzhakhov", "Vadelov", "Vagabov", "Vakhaev", "Vakhayev", "Vakhidov",
  "Validov", "Varaev", "Yakubov", "Yamadaev", "Yandarbiev", "Yandarbin", "Yandarbiyev",
  "Yandarov", "Yarakhmedov", "Yenaldiyev", "Yosopov", "Yussupov", "Yusufov", "Zakayev", "Zaki",
  "Zangiev", "Zantaria", "Zavgayev", "Zaynutdinov", "Zelimkhanov", "Zhakomikhov", "Zhemukhov",
  "Zoloyev", "Zubayraev", "Zyovgin"
};

const char* GEORGIAN_MEN[] = {
  "Abel", "Abraam", "Abram", "Adam", "Akaki", "Aleksandre", "Aleksi", "Ambrosi", "Amiran",
  "Anatoli", "Andria", "Andro", "Anri", "Anton", "Anzor", "Archil", "Ardalion", "Avksenti",
  "Avtandil", "Avto", "Baadur", "Badri", "Bagrat", "Besarion", "Beso", "Bidzina", "Boris",
  "Dachi", "Daniel", "Danieli", "Davit", "Daviti", "Demetre", "Dima", "Dimitri", "Eduard",
  "Eldar", "Erekle", "Evgeni", "Gabriel", "Gabrieli", "Gaioz", "Galaktion", "Gela", "Genadi",
  "Geno", "Gigi", "Gio", "Giorgi", "Givi", "Gocha", "Goga", "Gogi", "Grigol", "Guram", "Gurgen",
  "Iakob", "Iason", "Ilia", "Imeda", "Ioane", "Iona", "Ioseb", "Irakli", "Isidore", "Iuri",
  "Ivane", "Jemal", "Joni", "Karlo", "Koba", "Konstantine", "Korneli", "Lado", "Lasha",
  "Lavrenti", "Levan", "Luka", "Maksime", "Malkhaz", "Malkhazi", "Mamuka", "Mate", "Meliton",
  "Merab", "Mevlud", "Mikheil", "Mirian", "Misho", "Murtaz", "Nika", "Niko", "Nikoloz",
  "Nikusha", "Nodar", "Noe", "Okropir", "Oleg", "Otar", "Pavle", "Petre", "Pridon", "Pridoni",
  "Ramaz", "Ramazi", "Revaz", "Revazi", "Reziko", "Roland", "Rostom", "Saba", "Sandro", "Sergi",
  "Sergo", "Shalva", "Shota", "Simon", "Simoni", "Soso", "Spartak", "Stepane", "Tamaz",
  "Tamazi", "Tariel", "Tedore", "Teimuraz", "Teimurazi", "Temo", "Temur", "Temuri", "Tengiz",
  "Teo", "Terenti", "Toma", "Tornike", "Vakhtang", "Valeri", "Valerian", "Vano", "Varlaam",
  "Varlam", "Vasil", "Vaso", "Vazha", "Vepkhia", "Vladimer", "Zaal", "Zakaria", "Zaur", "Zurab",
  "Zviad", "Zviadi"
};
const char* GEORGIAN_WOMEN[] = {
  "Aleksandra", "Alisa", "Ana", "Anano", "Anastasia", "Aneta", "Ani", "Anuki", "Baia",
  "Barbare", "Bedisa", "Darejan", "Darejani", "Diana", "Eka", "Ekaterine", "Elene", "Elisabed",
  "Eliso", "Eliza", "Elza", "Ema", "Endzela", "Eter", "Eteri", "Eva", "Gigi", "Gulisa",
  "Gulnara", "Gulnaz", "Inga", "Irina", "Irine", "Irma", "Iulia", "Izolda", "Ketevan", "Keti",
  "Keto", "Khatuna", "Kristine", "Lali", "Lana", "Leila", "Lela", "Lena", "Lia", "Liana",
  "Lidia", "Liza", "Luba", "Madona", "Maia", "Makvala", "Manana", "Mari", "Mariam", "Mariami",
  "Marika", "Marina", "Marine", "Marta", "Medea", "Megi", "Melano", "Meri", "Mimoza", "Mzia",
  "Nana", "Nanuli", "Nata", "Natalia", "Natela", "Natia", "Nestan", "Nestani", "Nia", "Nino",
  "Ninutsa", "Nitsa", "Nona", "Nutsa", "Rusiko", "Ruska", "Rusudan", "Rusudani", "Salome",
  "Sidonia", "Sopia", "Sopio", "Svetlana", "Taia", "Tamar", "Tamara", "Tamari", "Tatiana",
  "Tea", "Tekla", "Teo", "Teona", "Tina", "Tinatin", "Tinatini", "Tsisana", "Tsisia", "Tsiuri",
  "Vardo", "Venera", "Vera", "Veriko", "Viktoria"
};
const char* GEORGIAN_SURNAMES[] = {
  "Abakelia", "Abashidze", "Abazasdze", "Abkhazava", "Abkhazi", "Abramashvili", "Abuladze",
  "Abuserisdze", "Adamadze", "Adamashvili", "Agiashvili", "Alasania", "Aleksidze",
  "Amaghlobeli", "Ambrosishvili", "Amilakhvari", "Amiranashvili", "Amurvelashvili",
  "Andriashvili", "Arabuli", "Arsenadze", "Arsenishvili", "Aslanishvili", "Bagrationi",
  "Bakhsoliani", "Balanchine", "Balanchivadze", "Balmahiya", "Baramia", "Baramiya",
  "Barbareshvili", "Basilashvili", "Begashvili", "Bejanidze", "Bekauri", "Beradze", "Beria",
  "Berikashvili", "Beriya", "Beselia", "Bigvava", "Bitadze", "Bobokhidze", "Bombi", "Buchukuri",
  "Bukia", "Chabukiani", "Chachibaia", "Chakhunashvili", "Chaladze", "Chanturiya",
  "Chavchavadze", "Chekurishvili", "Chikaidze", "Chikhladze", "Chikobava", "Chikoidze",
  "Chikovani", "Chkhenkeli", "Chkhetidze", "Chkheydze", "Chkonia", "Chubinidze", "Dalakishvili",
  "Damenia", "Danelia", "Daneliya", "Dashka", "Datunashvili", "Davitadze", "Davitashvili",
  "Devadze", "Diasamidze", "Dokhadze", "Dolidze", "Dumbadze", "Dvalishvili", "Dzhugashvili",
  "Dzidzinashvili", "Elbaqidze", "Eliava", "Eristavi", "Gabichvadze", "Gabriadze", "Gakhokidze",
  "Gegechkori", "Geladze", "Gharibashvili", "Ghvaladze", "Gigolashvili", "Gigoshvili",
  "Giorgashvili", "Gloveli", "Gochadze", "Gogebashvili", "Gogishvili", "Gogorishvili",
  "Gorgadze", "Goridze", "Gorozia", "Gruzinsky", "Gugumberidze", "Gugushvili", "Gulordava",
  "Guramishvili", "Gurgenidze", "Guruli", "Gventsadze", "Gverdtsiteli", "Gviniashvili",
  "Hohitidze", "Honhadze", "Iagorashvili", "Iakobashvili", "Indzhgiya", "Iosebashvili",
  "Isakadze", "Ivanishvili", "Japaridze", "Jinjikhashvili", "Jintcharadze", "Jishkariani",
  "Kaadze", "Kajaia", "Kakashvili", "Kakhaberidze", "Kakhidze", "Kaladze", "Kaldani",
  "Kantariya", "Kargareteli", "Kashia", "Katsitadze", "Kavaleridze", "Kavtaradze",
  "Kechakmadze", "Kereselidze", "Khakhubia", "Kharadze", "Kharaishvili", "Khatidze",
  "Khelashvili", "Khetsuriani", "Khinikadze", "Khujadze", "Khurtsia", "Khurtsidze", "Khurtsiya",
  "Khutsishvili", "Kikaleishvili", "Kikodze", "Kipiani", "Kizilashvili", "Kiziria",
  "Kobakhadze", "Kobakhidze", "Kochadze", "Kokeladze", "Kokosadze", "Kontselidze",
  "Kopaleishvili", "Koridze", "Kotrikadze", "Kovzanadze", "Kublashvili", "Kuchuberiya",
  "Kukava", "Kumaritashvili", "Kupatadze", "Kushanashvili", "Kutateladze", "Kvachantiradze",
  "Kvaratskhelia", "Kvaratskheliya", "Kvavadze", "Kvernadze", "Kviraia", "Kvirkvelia",
  "Lapauri", "Lavada", "Lepsveridze", "Lezhava", "Lomishvili", "Lukashvili", "Machavariani",
  "Makharadze", "Makhviladze", "Malashkhia", "Mamageishvili", "Mamukashvili", "Mamukelashvili",
  "Mamulaishvili", "Mamulashvili", "Margvelashvili", "Matcharashvili", "Mchedlidze",
  "Mchedlishvili", "Mdivani", "Megrelishvili", "Melikishvili", "Melikov", "Melua",
  "Merabishvili", "Metreveli", "Mikadze", "Mikhelashvili", "Mindeli", "Mtchedlishvili",
  "Murtov", "Naqopia", "Narimanidze", "Nikoladze", "Nikolaishvili", "Nikolozishvili",
  "Nishnianidze", "Nizharadze", "Ochkhikidze", "Omanidze", "Orbeliani", "Ordzhonikidze",
  "Orjonikidze", "Osiashvili", "Otarashvili", "Paichadze", "Paikashvili", "Paikidze",
  "Partskhaladze", "Pavliashvili", "Petriashvili", "Pirtskhalava", "Pirvelashvili", "Pkhakadze",
  "Putkaradze", "Qajaia", "Qatamadze", "Qazaishvili", "Ramazashvili", "Rapava", "Rcheulishvili",
  "Rekhviashvili", "Revazishvili", "Rogava", "Roinishvili", "Rostomashvili", "Rukhadze",
  "Rusidze", "Rustaveli", "Saakashvili", "Sabashvili", "Sajaia", "Sakvarelidze", "Salia",
  "Salukvadze", "Samadalashvili", "Shalvashvili", "Shamailov", "Sharashidze", "Shaverzashvili",
  "Shengelia", "Shevardnadze", "Shmailov", "Shotadze", "Shotashvili", "Sikharulidze",
  "Stepanishvili", "Sturua", "Suladze", "Sulkhanishvili", "Sutidze", "Svanidze", "Tabatadze",
  "Takidze", "Taktakishvili", "Tamazashvili", "Targamadze", "Tarielashvili", "Tatarashvili",
  "Tatishvili", "Tavdgiridze", "Tchintcharauli", "Tediashvili", "Tetrashvili", "Tevdoradze",
  "Tevzadze", "Tibilashvili", "Tkemaladze", "Tkeshelashvili", "Todua", "Topuria", "Tsereteli",
  "Tsignadze", "Tsikolia", "Tsinaridze", "Tsintsadze", "Tsiskaridze", "Tsiskarishvili",
  "Tsitsriashvili", "Tskhadadze", "Tskhoidze", "Tuskia", "Ujmajuridze", "Undiladze",
  "Vachnadze", "Vakhtangadze", "Vasadze", "Vashadze", "Vashaqmadze", "Veriya", "Virsaladze",
  "Yaakobishvili", "Yakobashvili", "Yurdanidze", "Zaalishvili", "Zakareishvili", "Zantaraia",
  "Zedhynydze", "Zhizhiashvili", "Zoidze", "Zosimovi", "Zurabashvili", "Zurabiani",
  "Zurabishvili", "Zviadadze", "Zviadauri"
};

const char* ARMENIAN_MEN[] = {
  "Abel", "Abraham", "Aleks", "Aleksandr", "Alen", "Andranik", "Ara", "Arakel", "Aram",
  "Ararat", "Arayik", "Areg", "Aren", "Ari", "Arman", "Armen", "Arsen", "Arshaluys", "Artak",
  "Artashes", "Artavazd", "Artur", "Ashot", "Avag", "Avedis", "Avet", "Avetik", "Avetis",
  "Azat", "Baghdasar", "Bagrat", "Bedros", "Boghos", "Daniel", "Davit", "Dikran", "Edik",
  "Eduard", "Edvard", "Gagik", "Galust", "Garegin", "Garen", "Garik", "Garnik", "Gegham",
  "Geghard", "Gevorg", "Ghazar", "Gohar", "Gor", "Grigor", "Gurgen", "Hagop", "Haig", "Haik",
  "Hakob", "Hamlet", "Harut", "Harutyun", "Hayk", "Henrik", "Hovhannes", "Hovik", "Hovo",
  "Hovsep", "Hrachya", "Hrayr", "Jirair", "Karapet", "Karekin", "Karen", "Keghart", "Kevork",
  "Khachatur", "Khachik", "Khajag", "Khazhak", "Khosrov", "Koryun", "Krikor", "Kristapor",
  "Leo", "Levon", "Manoug", "Manuk", "Manvel", "Mark", "Martiros", "Matevos", "Meruzhan",
  "Mesrop", "Mher", "Mihran", "Mikayel", "Mkhitar", "Mkrtich", "Monte", "Nairi", "Narek",
  "Nazar", "Nazaret", "Nerses", "Norair", "Norayr", "Norik", "Ohannes", "Petros", "Poghos",
  "Rafayel", "Razmik", "Rouben", "Ruben", "Rudolf", "Sahak", "Samvel", "Sargis", "Sarkis",
  "Sergo", "Sevan", "Simon", "Sisak", "Spartak", "Stepan", "Suren", "Taniel", "Taron", "Tigran",
  "Toros", "Vahagn", "Vahan", "Vahe", "Vardan", "Vardges", "Vartan", "Vazgen", "Vosgi", "Voski",
  "Yakob", "Yervand", "Yervant", "Zhirayr"
};
const char* ARMENIAN_WOMEN[] = {
  "Aghavni", "Aleks", "Almast", "Alvard", "Ameli", "Anahid", "Anahit", "Angelina", "Ani",
  "Anna", "Anoush", "Antaram", "Anush", "Anzhela", "Arax", "Arev", "Arevig", "Arevik",
  "Armenuhi", "Armine", "Arpi", "Arpine", "Arshaluys", "Astghik", "Berjouhi", "Diana", "Elen",
  "Eva", "Gadar", "Gayane", "Gohar", "Goharik", "Hasmik", "Haykanush", "Heghine", "Hourig",
  "Hranush", "Hripsime", "Hurik", "Karine", "Katar", "Knarik", "Kohar", "Lena", "Leyli",
  "Lilit", "Lucine", "Lucineh", "Luse", "Lusine", "Lusineh", "Lyusi", "Mane", "Maral",
  "Margarid", "Margarit", "Mari", "Maria", "Mariam", "Marieta", "Marine", "Mayranush", "Meline",
  "Meri", "Naira", "Nane", "Nare", "Narine", "Nazaret", "Nune", "Perchuhi", "Ruzan", "Ruzanna",
  "Satenik", "Sevan", "Shushan", "Shushanik", "Silva", "Siran", "Siranush", "Sirvard",
  "Sirvart", "Sofi", "Sofya", "Sona", "Srbuhi", "Susanna", "Svetlana", "Syune", "Syuzanna",
  "Syuzi", "Taguhi", "Takouhi", "Talin", "Taline", "Tatev", "Tatevik", "Varduhi", "Vartouhi",
  "Venera", "Viktorya", "Vosgi", "Voski", "Yeva", "Zabel", "Zaruhi"
};
const char* ARMENIAN_SURNAMES[] = {
  "Abadjian", "Abajian", "Abajyan", "Abasyan", "Abazyan", "Abelian", "Abelyan", "Abgarian",
  "Abgaryan", "Abkarian", "Abkaryan", "Abrahamian", "Abrahamyan", "Adamalyan", "Adamian",
  "Adamyan", "Agajanian", "Agamalyan", "Agassi", "Aghabegian", "Aghajanian", "Aghajanyan",
  "Aghapapian", "Aghasarian", "Aghasaryan", "Aghasian", "Agopian", "Agopyan", "Aharonian",
  "Aharonyan", "Ajemian", "Akayan", "Akelian", "Akelyan", "Akkelian", "Akobian", "Akobyan",
  "Akopian", "Akopov", "Akopyan", "Alahverdian", "Alaverdian", "Alaverdyan", "Aleksanian",
  "Aleksanyan", "Alexanian", "Alikhanyan", "Allahverdyan", "Altounian", "Amoyan", "Amramyan",
  "Ananyan", "Andonian", "Andranian", "Andreasyan", "Antanyan", "Antonian", "Antonyan",
  "Aprahamian", "Arabian", "Arakelian", "Armenian", "Armenyan", "Arustamyan", "Arutchyan",
  "Arutyunov", "Arutyunyan", "Arzoumanian", "Asatryan", "Aslanian", "Aslanyan", "Asrian",
  "Asryan", "Atamian", "Atanesian", "Atanesyan", "Atayan", "Atoyan", "Avakyan", "Avalyan",
  "Avanesian", "Avanesyan", "Avdalyan", "Avedisian", "Avedissian", "Avenesyan", "Avetisian",
  "Ayrapetyan", "Ayvazyan", "Azarian", "Azaryan", "Azatyan", "Aznavour", "Aznavourian",
  "Aznavuryan", "Babaian", "Babajanian", "Babajanyan", "Babayan", "Babayants", "Badoyan",
  "Bagdasarian", "Baghdasarian", "Bagumyan", "Bahdasaryan", "Balian", "Baltyan", "Banaian",
  "Barseghyan", "Barthevian", "Basmajian", "Bazinyan", "Bedigian", "Bedikian", "Bedrossian",
  "Bejanyan", "Berberyan", "Boghossian", "Bogosian", "Bogossian", "Bombi", "Borzakian",
  "Boudjikanian", "Boyajian", "Boyajyan", "Burian", "Dadrian", "Daghlian", "Dallakyan",
  "Danielian", "Danielyan", "Darchinyan", "Darchynian", "Dashian", "Davidian", "Davitian",
  "Davtian", "Demirchyan", "Derderian", "Derderyan", "Derian", "Derkaloussian", "Donabedian",
  "Dourgarian", "Elbakyan", "Eranosyan", "Erkiletian", "Felekyan", "Fermanian", "Gaboyan",
  "Gabrielyan", "Galstian", "Garabekian", "Garapedian", "Garapetian", "Gareginyan", "Garsoyan",
  "Gasparian", "Gasparov", "Gasparyan", "Gaykovich", "Gazanchyan", "Gazarian", "Gazaryan",
  "Gevorkian", "Gevorkyan", "Ghazanchian", "Ghazanchyan", "Ghazarian", "Ghoogasian",
  "Ghoogassian", "Ghougasian", "Ghougassian", "Ghukasian", "Ghukassian", "Ghukasyan",
  "Ghushchyan", "Goukasian", "Goulamirian", "Grigorian", "Gukasyan", "Gulakyan", "Gulian",
  "Gyoletsyan", "Hachadorian", "Hairabedian", "Hairapetian", "Hairapetyan", "Hakobian",
  "Hakopian", "Hakopyan", "Hambardzumyam", "Haroutunian", "Harutiunyan", "Harutunian",
  "Harutyunian", "Haykazun", "Hayrapetian", "Hayrapetyan", "Hmayakyan", "Hovakimyan",
  "Hovhannesyan", "Hovhannisian", "Hovsepian", "Hovsepyan", "Hryhorian", "Hryhoryan",
  "Ionesyan", "Ishkhanyan", "Israelyan", "Israyelyan", "Ivanian", "Ivanyan", "Jamgochian",
  "Jamgotchian", "Jamkojian", "Janibekyan", "Kacharyan", "Kagramanyan", "Kalanjian", "Kamalyan",
  "Karabedyan", "Karagulian", "Karakhanyan", "Karamanian", "Karamanukyan", "Karamanyan",
  "Karamyan", "Karapetian", "Kardashian", "Kardashyan", "Karkavandian", "Kartashyan",
  "Kasabyan", "Kashmanian", "Kashtalyan", "Kasparian", "Kasparov", "Kasparyan", "Katalyan",
  "Katanyan", "Kazanchian", "Kazanchyan", "Kazandjian", "Kazanjian", "Kazanjyan", "Kazarian",
  "Kazaryan", "Kellejian", "Kerian", "Keshishyan", "Keteyian", "Khachanov", "Khalatyants",
  "Khanagyan", "Khatchadourian", "Khatchatryan", "Khorchidian", "Khorchidyan", "Khorshidian",
  "Kirakosyan", "Kirlian", "Kocharyan", "Kouyoumdjian", "Madatyan", "Makhmudyan", "Malkasian",
  "Manassyan", "Manukian", "Mardian", "Margarian", "Margaryan", "Margosian", "Marikyan",
  "Markarian", "Markaryan", "Markossian", "Markosyan", "Martirosian", "Mashtots", "Matossian",
  "Melikov", "Melikyan", "Melkonyan", "Meloyan", "Mentsoian", "Mesrobian", "Mesrobyan",
  "Mesropian", "Mesropyan", "Mikaelyan", "Mikayelyan", "Minasian", "Minassian", "Minasyan",
  "Minosyan", "Misakian", "Missirlian", "Mkhitaryan", "Mkrtchian", "Mkrtychan", "Mkryan",
  "Mnatsakanyan", "Mukuchyan", "Muradyan", "Mushian", "Nacharyan", "Najarian", "Najaryan",
  "Nalbandian", "Nalbandyan", "Nasibyan", "Nazar", "Nazlukhanyan", "Nersesian", "Nersesyan",
  "Nicogosian", "Nigoyan", "Nihoyan", "Nikalayan", "Nikoghosyan", "Nikogosyan", "Nikoyan",
  "Odjakjian", "Oganesian", "Oganessian", "Oganesyan", "Ohanesian", "Ohanian", "Ohanyan",
  "Ovanessian", "Ovanesyan", "Ovsepyan", "Pahlevanyan", "Pakradounian", "Palian", "Papayan",
  "Papazian", "Papoyan", "Parsadanian", "Parsadanyan", "Parsamian", "Pashinyan", "Patrikyan",
  "Perikhanyan", "Petros", "Petrosian", "Petrossian", "Poghosian", "Poghossian", "Pogosian",
  "Pogossian", "Rostomian", "Rostomyan", "Rshtuni", "Rubenyan", "Saaryan", "Sahagian",
  "Sahakian", "Salti", "Sanosian", "Sarafian", "Sarafyan", "Sargis", "Sargsian", "Sarian",
  "Sarkeesian", "Sarkis", "Saroukhanian", "Sarukhanyan", "Selimyan", "Sergeyan", "Sevian",
  "Seyranian", "Shahbazyan", "Shahramanyan", "Shakarian", "Shakaryan", "Shakhnazarov",
  "Shakirzyan", "Shavershian", "Shmaryan", "Shushanyan", "Sibrian", "Simonian", "Sloyan",
  "Soghomonian", "Soghomonyan", "Sogomonian", "Sogomonyan", "Stepanian", "Tadevosyan",
  "Taghlian", "Taghlyan", "Tamamyan", "Tamasian", "Tamoyan", "Tanielian", "Tashjian",
  "Tatavian", "Tateo", "Tateossian", "Tatevosyan", "Tavitian", "Ter", "Terterian", "Terteryan",
  "Tevanyan", "Tjeknavorian", "Tomasian", "Tomassian", "Tomasyan", "Topchiyan", "Tovmasian",
  "Tovmassian", "Tovmasyan", "Trapizonyan", "Tsarukyan", "Tumasyan", "Udumyan", "Ukuzyan",
  "Unguryan", "Ustyan", "Vardanian", "Vardumyan", "Vartanyan", "Velijanyan", "Veropotvelyan",
  "Voskanyan", "Voskanyants", "Vratsian", "Yakubian", "Yeganyan", "Yeghiazaryan", "Yenokyan",
  "Yeranosyan", "Yesayan", "Yetarian", "Zakarian", "Zakaryan", "Zakharian", "Zakharyan",
  "Zhamkochian", "Zhamkochyan", "Zilcyan", "Zildjian", "Zulalyan"
};

const char* AZERI_MEN[] = {
  "Abalfaz", "Abbas", "Abdulla", "Abulfaz", "Adam", "Agha", "Ahmad", "Akbar", "Akif", "Ali",
  "Alikhan", "Alim", "Allahverdi", "Almaz", "Alparslan", "Altay", "Amil", "Amir", "Anar",
  "Anvar", "Arif", "Asif", "Aslan", "Ayan", "Ayaz", "Aydin", "Aykhan", "Azad", "Azar", "Aziz",
  "Baba", "Bakhtiyar", "Bashir", "Bayram", "Daniz", "Darya", "Davud", "Elchin", "Eldar",
  "Elgun", "Eljan", "Elkhan", "Elmir", "Elnur", "Elshad", "Elshan", "Elvin", "Emin", "Eshgin",
  "Fakhri", "Farhad", "Farid", "Fateh", "Fuad", "Gasim", "Gulu", "Gunay", "Gunduz", "Gurban",
  "Hafiz", "Hasan", "Heydar", "Hidayat", "Hikmat", "Huseyn", "Ibrahim", "Ilgar", "Ilham",
  "Ilkin", "Isa", "Isgandar", "Islam", "Ismayil", "Jafar", "Jahan", "Jahangir", "Jahid",
  "Jamal", "Jasur", "Javad", "Javid", "Javidan", "Jeyhun", "Kamal", "Kamran", "Kanan", "Karim",
  "Khayal", "Latif", "Mahammad", "Mahammadali", "Mahir", "Majid", "Mammad", "Matin", "Mehdi",
  "Mehman", "Mikayil", "Mirza", "Mubariz", "Murad", "Musa", "Muslum", "Mustafa", "Namig",
  "Nasib", "Natig", "Nazim", "Nihad", "Nijat", "Nur", "Nuran", "Nurlan", "Omar", "Omur",
  "Orkhan", "Parvin", "Parviz", "Polad", "Rafig", "Rahman", "Ramal", "Ramazan", "Ramil",
  "Ramin", "Ramiz", "Rashad", "Rasim", "Rasul", "Rauf", "Raul", "Ravan", "Rizvan", "Rovshan",
  "Ruslan", "Rustam", "Rza", "Sabir", "Sadig", "Sahib", "Sahil", "Said", "Sajjad", "Saleh",
  "Samir", "Sanan", "Shamil", "Subhan", "Suleyman", "Sultan", "Tahir", "Tamerlan", "Telman",
  "Tofig", "Toghrul", "Tunar", "Tunjay", "Tural", "Turan", "Turgut", "Ughur", "Ulvi", "Umid",
  "Umud", "Vafa", "Vagif", "Vahid", "Vugar", "Vusal", "Yaghmur", "Yagub", "Yunis", "Yusif",
  "Zafar", "Zaur", "Zeyd"
};
const char* AZERI_WOMEN[] = {
  "Adila", "Aisha", "Aliya", "Almaz", "Amina", "Arzu", "Asma", "Asmanur", "Asmar", "Asnad",
  "Ayan", "Aybaniz", "Aydan", "Aygul", "Aygun", "Ayla", "Aylin", "Aynur", "Aynura", "Aysel",
  "Aysha", "Ayshan", "Aysu", "Aytaj", "Aytan", "Bahar", "Banu", "Chichak", "Damla", "Daniz",
  "Darya", "Dilak", "Duyghu", "Elay", "Elchin", "Elmira", "Elnara", "Farah", "Farida", "Fatima",
  "Fatma", "Fidan", "Firuza", "Gular", "Gulay", "Gulnar", "Gulnara", "Gulnaz", "Gulshan",
  "Gunash", "Gunay", "Gunel", "Hajar", "Havva", "Hijran", "Humay", "Ilaha", "Ilhama", "Inara",
  "Inji", "Irada", "Jahan", "Jala", "Jamila", "Javidan", "Kamala", "Khadija", "Khalida",
  "Khanim", "Khatira", "Khayala", "Konul", "Lala", "Laman", "Lamiya", "Leyla", "Leyli",
  "Madina", "Mahira", "Malahat", "Malak", "Maral", "Maryam", "Masuma", "Matanat", "Mehin",
  "Mehri", "Mehriban", "Melisa", "Nafas", "Naila", "Nargiz", "Narmin", "Narmina", "Nasiba",
  "Nazakat", "Nazli", "Nazrin", "Nigar", "Nilay", "Nilufar", "Nur", "Nuran", "Nurana", "Nuray",
  "Ofeliya", "Omur", "Parvana", "Parvin", "Rahila", "Rana", "Roya", "Rubaba", "Rugayya",
  "Saadat", "Sabina", "Sadagat", "Saida", "Sakina", "Sama", "Samira", "Samra", "Seljan",
  "Sevda", "Sevil", "Sevinj", "Shabnam", "Shahla", "Shams", "Solmaz", "Sultan", "Sunay",
  "Tahira", "Tarana", "Turan", "Ulkar", "Ulviyya", "Ummugulsum", "Vafa", "Vusala", "Yaghmur",
  "Yegana", "Zahra", "Zarifa", "Zemfira", "Zeynab", "Zuleykha", "Zulfiyya", "Zumrud"
};
const char* AZERI_SURNAMES[] = {
  "Abassov", "Abbasguliyev", "Abbasli", "Abbaszada", "Abdulayev", "Abdullazada", "Abdulov",
  "Abdulsamadov", "Abdurahmanov", "Abuzarli", "Abuzarov", "Adigozalov", "Adigozalzada",
  "Adilov", "Afandiyev", "Aghabalayev", "Aghahuseynov", "Aghakishiyev", "Aghalarzada",
  "Aghamaliyev", "Aghasiyev", "Aghazada", "Ahadov", "Ahmadli", "Ahmadzada", "Akbarov",
  "Akhmedov", "Akhundov", "Akhundzada", "Alakbarov", "Alasgarli", "Alasgarov", "Alibayli",
  "Alikhanov", "Alili", "Alimammadov", "Alimardanov", "Alirzayev", "Aliverdibayov", "Alizada",
  "Alizade", "Allahguliyev", "Allahveranov", "Allahverdi", "Allahverdizada", "Allahyarov",
  "Amiraslanov", "Amirov", "Amrahov", "Arablinsky", "Asadli", "Asadov", "Asadullayev",
  "Asgarov", "Ashrafov", "Ashurbayli", "Ashurbeyli", "Aslanli", "Aslanov", "Atakishiyev",
  "Aydamirov", "Ayyubov", "Azeri", "Azimov", "Azizbayli", "Azizov", "Badalbayli", "Baghirli",
  "Baghirov", "Baghirzada", "Bahramov", "Bakhshaliyev", "Bakhshiyev", "Bakhtiyarov", "Bakirov",
  "Balakishiyev", "Balayev", "Baran", "Bashirov", "Bayramli", "Begum", "Behbudlu", "Behbudov",
  "Budagov", "Burjaliyev", "Butayev", "Chobanov", "Dadashov", "Damirov", "Dashdamirov", "Davud",
  "Davudov", "Dovlatov", "Dunyamaliyev", "Dzhabbarly", "Elchibay", "Eldarov", "Eldarzada",
  "Eminov", "Emirov", "Eynullayev", "Eyvazov", "Eyyubov", "Farajov", "Farhadov", "Farmanov",
  "Farzaliyev", "Fataliyev", "Feyzullayev", "Fiziev", "Gadiraghayev", "Gadirov", "Gadzhiev",
  "Gafarov", "Gahramanov", "Galandarov", "Gambar", "Gambarli", "Gamidov", "Ganbarov", "Garaev",
  "Garayev", "Gasimov", "Gasimzada", "Gasimzade", "Gorkhmazov", "Goyushov", "Gozalov",
  "Gudratov", "Gul", "Gulamov", "Guluyev", "Guluzada", "Gurbanli", "Gurbanzada", "Guseynzade",
  "Habibov", "Habibzada", "Hadiyev", "Hagverdiyev", "Hajibababayov", "Hajili", "Hajinsky",
  "Hajiyev", "Hajizada", "Hamidov", "Hamzayev", "Hasanli", "Hasanzada", "Hashimov", "Hasratov",
  "Heybatov", "Heydarov", "Hidayatov", "Humbatov", "Huseynli", "Huseynov", "Huseynzada",
  "Ibadov", "Ibrahimli", "Idrisov", "Ilyasov", "Imamguliyev", "Imanguliyev", "Imanov",
  "Iravani", "Isayev", "Isazada", "Isgandarov", "Iskandarov", "Islamov", "Ismayilli",
  "Ismayilzada", "Ismiyev", "Israfilov", "Israyilov", "Jabbarli", "Jabbarov", "Jabrayilov",
  "Jafarli", "Jafarzada", "Jahangirov", "Jalilov", "Jamalov", "Jamilov", "Jamshidov", "Javadov",
  "Javadzada", "Kalbaliyev", "Kamalov", "Kamilov", "Karimdukht", "Karimli", "Karimzada",
  "Kazimov", "Khaligov", "Khalilov", "Khalilzada", "Khidirli", "Khidirov", "Khudaverdiyev",
  "Khudayarov", "Kocharli", "Kul", "Kuliyev", "Latifov", "Lazimov", "Lunev", "Lynkhtin",
  "Madatov", "Magsudov", "Maharramli", "Maharramov", "Mahmudov", "Majidov", "Malikli",
  "Malikov", "Mamadov", "Mammadaliyev", "Mammadguluzada", "Mammadhasanov", "Mammadhuseynov",
  "Mammadli", "Mammadrzayev", "Manafov", "Mansurov", "Mardanov", "Masimov", "Mehdiyev",
  "Mehdizada", "Mehraliyev", "Mehtiyev", "Melikov", "Mikayilov", "Miraliyev", "Mirgasimzada",
  "Mirishli", "Mirzazada", "Mohsunov", "Mollazada", "Movsumov", "Mukhtarov", "Muradov",
  "Mursalov", "Murshudov", "Murtuzov", "Musai", "Musavi", "Musazada", "Muslimov", "Muslumov",
  "Mustafazada", "Mutallibov", "Mutallibzada", "Mutallimov", "Muzaffarov", "Nabiyev", "Nadirov",
  "Naghiyev", "Nagiyev", "Najafov", "Najafzade", "Namazov", "Narimanov", "Nasibov",
  "Nasipbeyli", "Nasirov", "Nasrullayev", "Nazirov", "Nematov", "Niftaliyev", "Novruzlu",
  "Novruzov", "Nuraddinov", "Nuriyev", "Orujov", "Osmanli", "Osmanov", "Panahov", "Pashayev",
  "Pashazada", "Poladov", "Rafiyev", "Rahimli", "Rahimov", "Rahimzada", "Rahmanov", "Rajabov",
  "Ramazanov", "Rashidov", "Rasulov", "Rasulzada", "Rizvanov", "Rustamli", "Rustamov",
  "Rustamzada", "Rzaguliyev", "Rzazada", "Sabirov", "Sadikhli", "Safaraliyev", "Safarli",
  "Safarov", "Salahov", "Salamov", "Salei", "Salimov", "Salmanov", "Samadov", "Samadzada",
  "Samirov", "Sardarov", "Sariyev", "Sattarov", "Seyfullayev", "Seyidov", "Seyidzada",
  "Shabanov", "Shafiyev", "Shahbazov", "Shahmaliyev", "Shamilov", "Sharifov", "Shikhaliyev",
  "Shikhalizada", "Shikhlinsky", "Shiraliyev", "Shirinov", "Shirmammadov", "Shukurov",
  "Solkhayev", "Subhanov", "Suleymanov", "Taghiyev", "Taghizada", "Tagiyev", "Tahirov",
  "Tahirzada", "Tahmazov", "Talibov", "Talibzada", "Tanriverdiyev", "Tapdigov", "Tarverdiyev",
  "Temirov", "Teymurov", "Teymurzadeh", "Turabov", "Uzeyirov", "Vahidov", "Vakilov",
  "Valikhanov", "Valiyev", "Valizada", "Vazirov", "Verdiyev", "Verdizada", "Yabbarov",
  "Yagublu", "Yaguboghlu", "Yagubov", "Yagubzada", "Yahyayev", "Yolchuyev", "Yunusov",
  "Yusifov", "Yusifzada", "Zahidov", "Zakiyev", "Zalov", "Zamanov", "Zeynalli", "Zeynalov",
  "Ziyadov", "Zulfugarov"
};

// Not to be met by chance: real, well-known people
const char* REAL_PEOPLE[] = {
  "Shamil Basayev", "Movsar Barayev", "Dzhokhar Dudayev", "Dzhokhar Dudaev", "Dzhokhar Tsarnaev",
  "Tamerlan Tsarnaev", "Aslan Maskhadov", "Zelimkhan Yandarbiev", "Zelimkhan Yandarbiyev",
  "Zelimkhan Khangoshvili", "Akhmed Zakayev", "Khamzat Chimaev", "Islam Makhachev",
  "Magomed Ankalaev", "Umar Nurmagomedov", "Shamil Gaziyev", "Magomed Ozdoev", "Alan Dzagoev",
  "Ilham Aliyev", "Lavrenti Beria", "Lavrenti Beriya", "Ioseb Dzhugashvili", "Merab Dvalishvili",
  "Mikheil Saakashvili", "Irakli Gharibashvili", "Bidzina Ivanishvili", "Eduard Shevardnadze",
  "Giorgi Kvirkvelia", "Zurab Tsereteli", "Zviad Gamsakhurdia"
};

#define COUNT(a) int(sizeof(a) / sizeof((a)[0]))
struct People { const char** men; int nm; const char** women; int nw; const char** sur; int ns; };
#define PEOPLE(p) { p##_MEN, COUNT(p##_MEN), p##_WOMEN, COUNT(p##_WOMEN), p##_SURNAMES, COUNT(p##_SURNAMES) }
const People PEOPLES[] = { PEOPLE(NORTH), PEOPLE(NORTH), PEOPLE(GEORGIAN), PEOPLE(ARMENIAN), PEOPLE(AZERI) };

const People& any_people() { return PEOPLES[rng(0, COUNT(PEOPLES) - 1)]; }

// A woman's surname takes an -a after -ov, -ev and -in; one that ends in a
// vowel, or an Armenian -yan, stays as it is
std::string her_surname(const std::string &s)
{
  std::string e = s.size() > 2 ? s.substr(s.size() - 2) : "";
  return (e == "ov" || e == "ev" || e == "in") ? s + "a" : s;
}
}

std::string History::bandit_surname()
{
  const People &p = any_people();
  return p.sur[rng(0, p.ns - 1)];
}

std::string History::bandit_name(bool male)
{
  while (true) {
    const People &p = any_people();
    std::string sur = p.sur[rng(0, p.ns - 1)];
    std::string ret = male ? p.men[rng(0, p.nm - 1)] : p.women[rng(0, p.nw - 1)];
    ret += " " + (male ? sur : her_surname(sur));
    bool real = false;
    for (int i = 0; i < COUNT(REAL_PEOPLE); i++) real = real || ret == REAL_PEOPLE[i];
    if (!real) return ret;
  }
}
