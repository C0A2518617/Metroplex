#pragma once
#include <cstddef>
#include <cstdint>
namespace metroplex::review {
// MSVC 19.44 /O2, generated from untouched HEAD 31a01c9 on 2026-10-08.
// The older GCC 14.2 fixtures differ because procedural float arithmetic is
// hashed bit-for-bit. This table preserves a same-compiler pre-change baseline.
inline std::uint64_t baseline_hash(std::size_t slot,std::uint64_t gcc_hash) {
#if defined(_MSC_VER)
    switch(slot) {
    case 3:return 16718169407027361219ULL;
    case 4:return 5842060683546565577ULL;
    case 5:return 6987218312967599645ULL;
    case 6:return 6753692943051120465ULL;
    case 7:return 14172043348663899149ULL;
    case 10:return 7737741611536185733ULL;
    case 11:return 13772560381448460696ULL;
    case 12:return 11955135335466432371ULL;
    case 13:return 17221492609238490031ULL;
    case 14:return 6489014924030041079ULL;
    case 15:return 9692861123507914060ULL;
    case 16:return 7649645793193492718ULL;
    case 17:return 12824914016489913975ULL;
    case 18:return 8330879242300746172ULL;
    case 19:return 4108282487365812456ULL;
    case 20:return 10184486807891537252ULL;
    case 21:return 16054531936155018187ULL;
    case 22:return 14392557319806184821ULL;
    case 23:return 5754352977961722021ULL;
    case 24:return 8728602110913815288ULL;
    case 25:return 4414318321515390359ULL;
    case 26:return 826943446039110952ULL;
    case 27:return 17177373377808398838ULL;
    case 28:return 9186588735018371111ULL;
    case 29:return 8793566570346818126ULL;
    case 30:return 16649786037322458672ULL;
    case 31:return 11298477287928866389ULL;
    case 32:return 10531102200521577529ULL;
    case 33:return 14604672686162418691ULL;
    case 34:return 6527520399292108487ULL;
    case 35:return 3003830962647807184ULL;
    case 39:return 2259609205580717215ULL;
    case 40:return 3664205622191245391ULL;
    case 41:return 8545850731526104370ULL;
    case 42:return 6770710797462435502ULL;
    case 45:return 8833081807414236208ULL;
    case 46:return 11070914881549006365ULL;
    case 47:return 6947485547587198557ULL;
    case 48:return 3290286929675378403ULL;
    case 49:return 18088696361356673001ULL;
    case 50:return 11876111415975441157ULL;
    case 51:return 17374527845611064179ULL;
    case 52:return 14184962267898994366ULL;
    case 53:return 7093048705782349645ULL;
    case 54:return 3850655792335467720ULL;
    case 55:return 17428351647576800708ULL;
    case 56:return 9777243430798200456ULL;
    case 57:return 17267929172740691903ULL;
    case 58:return 10514247318519097863ULL;
    case 59:return 16731874009854680591ULL;
    case 60:return 4384778636868138393ULL;
    case 61:return 12569275833421399786ULL;
    case 62:return 4909134467009161465ULL;
    case 63:return 8830108055719553944ULL;
    case 64:return 4507019223828808142ULL;
    case 65:return 13729655584488163846ULL;
    case 66:return 6138511488061144148ULL;
    case 67:return 15096282121872450525ULL;
    case 68:return 17346058626336935557ULL;
    case 69:return 13273437066552263907ULL;
    case 70:return 14714935414740415312ULL;
    case 71:return 6425582995206332818ULL;
    case 72:return 2998612431488742721ULL;
    case 73:return 6993596845899171033ULL;
    case 74:return 866401358540008904ULL;
    case 75:return 14011273242960318669ULL;
    case 76:return 10117775834997573938ULL;
    case 77:return 4907929927323852128ULL;
    case 78:return 5593330704011813143ULL;
    case 79:return 7719359953634516068ULL;
    case 80:return 8874055784356802132ULL;
    default:break;
    }
#else
    (void)slot;
#endif
    return gcc_hash;
}
}
