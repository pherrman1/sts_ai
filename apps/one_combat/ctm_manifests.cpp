#include "combat_transition_runtime_detail.h"
#include "combat_transition_near_full.h"
#include "compact_tree.h"
#include "run_features.h"
#include "constants/Cards.h"
#include "constants/MonsterEncounters.h"
#include "constants/Potions.h"
#include "constants/Relics.h"
#include "constants/Rooms.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <limits>
#include <memory>
#include <numeric>
#include <openssl/evp.h>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

namespace one_combat {
namespace combat_transition_runtime_detail {
// The production A0 CTM stack since 2026-10-17: pathb-r2 with only its Ritual Dagger heads
// refit on corrected-producer rows (ledger §507, owner override of one no-regression margin)
// and the writhingRitual capability, so Writhing Mass with a Ritual Dagger is supported.
// These are the exact bytes of its research-candidate manifest
// (docs/experiments/evidence/ctm_ritual_refit_20261017/candidate-manifest.json).
constexpr char kRitualRefitProductionCandidateManifest[]=R"json({
  "activeLizard": {
    "candidateId": "active-lizard-mechanical-q-learned-r-t2",
    "candidateManifestSha256": "15da76f4ab3d8bdf74f04f17176fcdc4f6a1fe5ea792497a2e3cf12b29964617",
    "frozenQrArtifactSha256": "1f84297b48a44e9da7872f406f0a7c27fd3a8861fd001dc0fbb36379801b7e39",
    "rModel": {
      "featureMean": [
        0.8445601195995526
      ],
      "featureScale": [
        0.19684100508001456
      ],
      "standardizedCoefficients": [
        2.376042280595386,
        0.852911158290625
      ]
    },
    "rModelSha256": "394d4889e66d39759cca8975a10d959f14919ce30fe18af5cffaf806c413466b"
  },
  "candidateId": "pathb-r2-ritual-refit",
  "capabilities": {
    "fast": {
      "escape": {
        "checkpointSha256": "d63c829c019e7e2798232e4f3bcfc5ac02a93d74c33000634d075e36bb0cc5f7"
      },
      "lizardBrew": {
        "rModel": {
          "featureMean": [
            0.9220745124444445
          ],
          "featureScale": [
            0.1254272163284112
          ],
          "standardizedCoefficients": [
            1.9365468362108325,
            0.5448779953885916
          ]
        }
      },
      "lizardFairy": {},
      "writhingRitual": {}
    },
    "standard": {
      "escape": {
        "checkpointSha256": "8c5ab91fb9d88be3fedc30c0afb5ccf4839a87c8df0aa07e132301d6e11ea4ac"
      },
      "writhingRitual": {}
    }
  },
  "domainSha256": "011fd040cce01c69497af2a07c737f8f1a2e753680ab02a298939f8b90d7a4b7",
  "fast": {
    "artifactSha256": "3bbff6b6a413a24dde5c760212828decb8578ff38d5456c0f414d9cbd048bdec",
    "downstreamCheckpointSha256": "06709aed52532085e99a47c5c7f07174a915038227232954cc16d60fa35809d4",
    "maxHpHpCheckpointSha256": "006a5e08fde3d634a4f4b2e482059401c0b1bba58b93c4d59d8263ee026da60f",
    "potionSpecialistCheckpointSha256": "ccf2a504308d4b6f3c1b73d3766abbdb9a4d360e4610288f53e055ddea897811",
    "survival": {
      "checkpointSha256": "0a1b72ee75cb059c6c2398f69bf7aeb536c41f0a55dcaf6b193c46e28fff6a15",
      "preparedManifestSha256": "99eef8e2cb67e2f858a39d83acf741993572baaa0dfe47e36e4eb7d6ffc3386e",
      "preparedSha256": "719c9a44dd5aec612eb2ea76621f0bd0b39f09ab75216aaee9d7e0c7a0e62091",
      "scalarInvSha256": "f9271e11abc2c2e3abe02fa2f96726220283a63d6f853d4f9b56144a542b8f03",
      "scalarMeanSha256": "1f72985840a3dce838d2849834bff4876b58d3f8e4b0235ebac8565e7b60f0c4"
    }
  },
  "schema": "ctm_research_candidate_v3",
  "standard": {
    "artifactSha256": "2f0f5d974c6bf178c238dbeb6ae5e6e632c08cff10aee699da296f5d7a9f9b0e",
    "sources": {
      "HP": "9b2194fba7ff2d6c285e1ca47275afe4ff3699f98c744a42f9890be049ebf3ab",
      "downstream": "95e07d97c34a2b220a2ed5d570b2680b190f647c5a5cca945c52a2109e8cd0f0",
      "maxHP": "045ce23c1fe62253eb4f0f0d6ad0754e4c6455db823c0caa8225485fd20b2938",
      "potion": "e506d8c68b73cbfcdf826d8ab3a1653f8b468d16f5ad32a50099c241ef4565ef",
      "survival": "bb422855174d76e92c3ce7f4fa21097be154173685e05af387cc4fb527acad8e"
    }
  },
  "supportCensus": {
    "allSupportedIndexSha256": "8f8f186b07c28b1b5dd47cb02d87826b32300a5aae9367a14e7085c4f37e0d0a",
    "testSupportedIndexSha256": "83991199cdb67f02a3a0f77e9fc75b1b6619736b37c639adf24c28d5998185b9"
  }
}
)json";
constexpr char kRitualRefitProductionCandidateManifestSha256[]="1a13abb74b655fa5676b43b1a5f17929b0897cebfd1023f8f20d0a346c202b0e";
// The previous production CTM stack: the §423 Lizard-capable pathb-r2 candidate, promoted with its
// artifact bytes unchanged. These are the exact bytes of its ctm_research_candidate_v3 manifest
// (candidate-v3-lizard.json, 64da1776), so a default load pins exactly what the §423 and §426
// runs pinned through STS_CTM_RESEARCH_CANDIDATE_MANIFEST. It differs from the #418 manifest
// below only in the fast artifact (c6d56bbc) and its lizardFairy/lizardBrew capabilities.
constexpr char kProductionCandidateManifest[]=R"json({
  "activeLizard": {
    "candidateId": "active-lizard-mechanical-q-learned-r-t2",
    "candidateManifestSha256": "15da76f4ab3d8bdf74f04f17176fcdc4f6a1fe5ea792497a2e3cf12b29964617",
    "frozenQrArtifactSha256": "1f84297b48a44e9da7872f406f0a7c27fd3a8861fd001dc0fbb36379801b7e39",
    "rModel": {
      "featureMean": [
        0.8445601195995526
      ],
      "featureScale": [
        0.19684100508001456
      ],
      "standardizedCoefficients": [
        2.376042280595386,
        0.852911158290625
      ]
    },
    "rModelSha256": "394d4889e66d39759cca8975a10d959f14919ce30fe18af5cffaf806c413466b"
  },
  "candidateId": "pathb-r2",
  "capabilities": {
    "fast": {
      "escape": {
        "checkpointSha256": "d63c829c019e7e2798232e4f3bcfc5ac02a93d74c33000634d075e36bb0cc5f7"
      },
      "lizardBrew": {
        "rModel": {
          "featureMean": [
            0.9220745124444445
          ],
          "featureScale": [
            0.1254272163284112
          ],
          "standardizedCoefficients": [
            1.9365468362108325,
            0.5448779953885916
          ]
        }
      },
      "lizardFairy": {}
    },
    "standard": {
      "escape": {
        "checkpointSha256": "8c5ab91fb9d88be3fedc30c0afb5ccf4839a87c8df0aa07e132301d6e11ea4ac"
      }
    }
  },
  "domainSha256": "011fd040cce01c69497af2a07c737f8f1a2e753680ab02a298939f8b90d7a4b7",
  "fast": {
    "artifactSha256": "c6d56bbc959f4d5de8fe1dd57f58a922112cd8323bcbac9711e0aecda93f5a3c",
    "downstreamCheckpointSha256": "06709aed52532085e99a47c5c7f07174a915038227232954cc16d60fa35809d4",
    "maxHpHpCheckpointSha256": "006a5e08fde3d634a4f4b2e482059401c0b1bba58b93c4d59d8263ee026da60f",
    "potionSpecialistCheckpointSha256": "ccf2a504308d4b6f3c1b73d3766abbdb9a4d360e4610288f53e055ddea897811",
    "survival": {
      "checkpointSha256": "0a1b72ee75cb059c6c2398f69bf7aeb536c41f0a55dcaf6b193c46e28fff6a15",
      "preparedManifestSha256": "99eef8e2cb67e2f858a39d83acf741993572baaa0dfe47e36e4eb7d6ffc3386e",
      "preparedSha256": "719c9a44dd5aec612eb2ea76621f0bd0b39f09ab75216aaee9d7e0c7a0e62091",
      "scalarInvSha256": "f9271e11abc2c2e3abe02fa2f96726220283a63d6f853d4f9b56144a542b8f03",
      "scalarMeanSha256": "1f72985840a3dce838d2849834bff4876b58d3f8e4b0235ebac8565e7b60f0c4"
    }
  },
  "schema": "ctm_research_candidate_v3",
  "standard": {
    "artifactSha256": "b9188de03ed6cc0611094c108f607a8770a5d5c5f367c157851bc6af91f8d9cf",
    "sources": {
      "HP": "9b2194fba7ff2d6c285e1ca47275afe4ff3699f98c744a42f9890be049ebf3ab",
      "downstream": "95e07d97c34a2b220a2ed5d570b2680b190f647c5a5cca945c52a2109e8cd0f0",
      "maxHP": "045ce23c1fe62253eb4f0f0d6ad0754e4c6455db823c0caa8225485fd20b2938",
      "potion": "e506d8c68b73cbfcdf826d8ab3a1653f8b468d16f5ad32a50099c241ef4565ef",
      "survival": "bb422855174d76e92c3ce7f4fa21097be154173685e05af387cc4fb527acad8e"
    }
  },
  "supportCensus": {
    "allSupportedIndexSha256": "8f8f186b07c28b1b5dd47cb02d87826b32300a5aae9367a14e7085c4f37e0d0a",
    "testSupportedIndexSha256": "83991199cdb67f02a3a0f77e9fc75b1b6619736b37c639adf24c28d5998185b9"
  }
}
)json";
constexpr char kProductionCandidateManifestSha256[]="64da17762b08114f28ae4d182fddde82da917951f4717bb95d352c42bc4a933e";
// The #418 production manifest (candidate-v3.json), kept built in so the pathb-r2 fast artifact
// without Lizard capabilities (90806c25) still loads without a manifest, for rollback and for
// reproducing runs made before the Lizard promotion. Both manifests declare candidate pathb-r2;
// a load picks the one that lists the artifact's bytes. Artifacts without researchCandidate
// metadata keep productionIdentity() (the pre-#418 stack).
constexpr char kPreviousProductionCandidateManifest[]=R"json({
  "activeLizard": {
    "candidateId": "active-lizard-mechanical-q-learned-r-t2",
    "candidateManifestSha256": "15da76f4ab3d8bdf74f04f17176fcdc4f6a1fe5ea792497a2e3cf12b29964617",
    "frozenQrArtifactSha256": "1f84297b48a44e9da7872f406f0a7c27fd3a8861fd001dc0fbb36379801b7e39",
    "rModel": {
      "featureMean": [
        0.8445601195995526
      ],
      "featureScale": [
        0.19684100508001456
      ],
      "standardizedCoefficients": [
        2.376042280595386,
        0.852911158290625
      ]
    },
    "rModelSha256": "394d4889e66d39759cca8975a10d959f14919ce30fe18af5cffaf806c413466b"
  },
  "candidateId": "pathb-r2",
  "capabilities": {
    "fast": {
      "escape": {
        "checkpointSha256": "d63c829c019e7e2798232e4f3bcfc5ac02a93d74c33000634d075e36bb0cc5f7"
      }
    },
    "standard": {
      "escape": {
        "checkpointSha256": "8c5ab91fb9d88be3fedc30c0afb5ccf4839a87c8df0aa07e132301d6e11ea4ac"
      }
    }
  },
  "domainSha256": "011fd040cce01c69497af2a07c737f8f1a2e753680ab02a298939f8b90d7a4b7",
  "fast": {
    "artifactSha256": "90806c25d784f7100b35ec755ad93756bf34d5aa297591891d5d3bb4314ba4f3",
    "downstreamCheckpointSha256": "06709aed52532085e99a47c5c7f07174a915038227232954cc16d60fa35809d4",
    "maxHpHpCheckpointSha256": "006a5e08fde3d634a4f4b2e482059401c0b1bba58b93c4d59d8263ee026da60f",
    "potionSpecialistCheckpointSha256": "ccf2a504308d4b6f3c1b73d3766abbdb9a4d360e4610288f53e055ddea897811",
    "survival": {
      "checkpointSha256": "0a1b72ee75cb059c6c2398f69bf7aeb536c41f0a55dcaf6b193c46e28fff6a15",
      "preparedManifestSha256": "99eef8e2cb67e2f858a39d83acf741993572baaa0dfe47e36e4eb7d6ffc3386e",
      "preparedSha256": "719c9a44dd5aec612eb2ea76621f0bd0b39f09ab75216aaee9d7e0c7a0e62091",
      "scalarInvSha256": "f9271e11abc2c2e3abe02fa2f96726220283a63d6f853d4f9b56144a542b8f03",
      "scalarMeanSha256": "1f72985840a3dce838d2849834bff4876b58d3f8e4b0235ebac8565e7b60f0c4"
    }
  },
  "schema": "ctm_research_candidate_v3",
  "standard": {
    "artifactSha256": "b9188de03ed6cc0611094c108f607a8770a5d5c5f367c157851bc6af91f8d9cf",
    "sources": {
      "HP": "9b2194fba7ff2d6c285e1ca47275afe4ff3699f98c744a42f9890be049ebf3ab",
      "downstream": "95e07d97c34a2b220a2ed5d570b2680b190f647c5a5cca945c52a2109e8cd0f0",
      "maxHP": "045ce23c1fe62253eb4f0f0d6ad0754e4c6455db823c0caa8225485fd20b2938",
      "potion": "e506d8c68b73cbfcdf826d8ab3a1653f8b468d16f5ad32a50099c241ef4565ef",
      "survival": "bb422855174d76e92c3ce7f4fa21097be154173685e05af387cc4fb527acad8e"
    }
  },
  "supportCensus": {
    "allSupportedIndexSha256": "8f8f186b07c28b1b5dd47cb02d87826b32300a5aae9367a14e7085c4f37e0d0a",
    "testSupportedIndexSha256": "83991199cdb67f02a3a0f77e9fc75b1b6619736b37c639adf24c28d5998185b9"
  }
}
)json";
constexpr char kPreviousProductionCandidateManifestSha256[]="d9d8377e19a37fd3a76dc3ebae0c882706d11d4bd0b4a3df41691e3cf4d39d5d";
std::unique_ptr<const nlohmann::json> parseEmbeddedManifest(const char *text,const char *sha256) {
    require(sha256Text(text)==sha256,"embedded production CTM candidate manifest SHA256 differs");
    return parseResearchCandidateIdentity(text);
}
// The built-in production manifests, current first.
const std::vector<const nlohmann::json *> &productionCandidateIdentities() {
    static const std::unique_ptr<const nlohmann::json> current=
        parseEmbeddedManifest(kProductionCandidateManifest,kProductionCandidateManifestSha256);
    static const std::unique_ptr<const nlohmann::json> previous=
        parseEmbeddedManifest(kPreviousProductionCandidateManifest,kPreviousProductionCandidateManifestSha256);
    static const std::unique_ptr<const nlohmann::json> ritualRefit=
        parseEmbeddedManifest(kRitualRefitProductionCandidateManifest,kRitualRefitProductionCandidateManifestSha256);
    static const std::vector<const nlohmann::json *> identities={ritualRefit.get(),current.get(),previous.get()};
    return identities;
}

// A declared HP domain (tools/ctm_hp_domain.py): the signed classes start where the
// highest enveloped pre HP reaches 1, the maxHP deltas stay production, and the
// SHA256 is recomputed over the sorted compact JSON exactly as Python writes it.
std::vector<int> declaredHpClasses(const nlohmann::json &domain,const nlohmann::json &maxHpClasses) {
    const char *why="combat runtime declared HP domain";
    requireObject(domain,{"min","max","classes","envelope","preCurHpRange","preMaxHpRange","maxHpDeltaValues","rule","sha256"},why);
    for(const char *key:{"min","max","classes"}) require(domain.at(key).is_number_integer(),why);
    for(const char *key:{"preCurHpRange","preMaxHpRange"}) {
        const auto &range=domain.at(key);
        require(range.is_array() && range.size()==2 && range[0].is_number_integer() && range[1].is_number_integer() &&
            range[0].get<int>()<=range[1].get<int>(),why);
    }
    const int low=domain.at("min"),high=domain.at("max"),count=domain.at("classes");
    const auto cur=domain.at("preCurHpRange").get<std::array<int,2>>(),max=domain.at("preMaxHpRange").get<std::array<int,2>>();
    require(cur[0]>=1 && cur[1]<=max[1] && max[0]>=1 && low==1-cur[1] && high>=0 && count==high-low+1 && count<=4096 &&
        domain.at("maxHpDeltaValues")==maxHpClasses && domain.at("envelope").is_string() && domain.at("rule").is_string(),why);
    auto unsigned_=domain;unsigned_.erase("sha256");
    require(domain.at("sha256").is_string() && sha256Text(unsigned_.dump())==domain.at("sha256").get<std::string>(),
        "combat runtime declared HP domain SHA256");
    std::vector<int> classes;for(int i=low;i<=high;++i) classes.push_back(i);
    return classes;
}
// The bundled A20 stack (§470): the §443 Stage 4 Lizard candidate pathb-a20 (fast ae785ec2, standard e338506d,
// manifest 704f2a58) plus the boss calibration fit on Stage 1 VALIDATION rows. Built in under
// STS_CTM_A20_HP_FINETUNE=0; by default its HP-head fine-tune below (ADR-0059). tools/ctm_finetune.py reads this one.
constexpr char kA20CandidateManifest[]=R"json({
  "activeLizard": {
    "candidateId": "active-lizard-mechanical-q-learned-r-t2",
    "candidateManifestSha256": "15da76f4ab3d8bdf74f04f17176fcdc4f6a1fe5ea792497a2e3cf12b29964617",
    "frozenQrArtifactSha256": "3ca66c941904fa86ec9caec87210529a207eabaa39851f565c773605b8b9ca4c",
    "rModel": {
      "featureMean": [
        0.7381432442056437
      ],
      "featureScale": [
        0.25821602861152476
      ],
      "standardizedCoefficients": [
        1.9390933205559342,
        1.0438830448425434
      ]
    },
    "rModelSha256": "fa8170f9b0c36be814f7ad1178a5f135664cef82c98e8715d35080eeb4292456"
  },
  "bossSurvivalLogitShift": -0.18325317250506112,
  "candidateId": "pathb-a20",
  "capabilities": {
    "fast": {
      "escape": {
        "checkpointSha256": "9db82c3180751e27198bb47c5fa31fa935baa41d4e7579b1151f34662aac8df0"
      },
      "lizardBrew": {
        "rModel": {
          "featureMean": [
            0.7107754880552632
          ],
          "featureScale": [
            0.26616081999875596
          ],
          "standardizedCoefficients": [
            2.073495688086136,
            0.9809218525066958
          ]
        }
      },
      "lizardFairy": {},
      "writhingRitual": {}
    },
    "standard": {
      "escape": {
        "checkpointSha256": "fed45e004991422ea676fae3b8749586e8c7f56400eaa3901f652d23762c3b3b"
      },
      "writhingRitual": {}
    }
  },
  "domainSha256": "011fd040cce01c69497af2a07c737f8f1a2e753680ab02a298939f8b90d7a4b7",
  "fast": {
    "artifactSha256": "ae785ec2e28ceb3755fb63a71534f873ed61a069a6c2e107ef4131a788af7b6b",
    "downstreamCheckpointSha256": "43242a584e6c6aa1c3e50f215deec98933d5d383c94abe32eeb6b4a968cb3c40",
    "maxHpHpCheckpointSha256": "c789b494307bac7dd23d89838a8de886481aea5aef5d5a8bec8711bfcd9b763a",
    "potionSpecialistCheckpointSha256": "3a41c06be0db9912089c1454b01790155ce0700d460eeb4c650899854e8151c8",
    "survival": {
      "checkpointSha256": "c316276143ca745e690af92f8fe9acb569e1913835289eb7227c6c6e5ccbf9c7",
      "preparedManifestSha256": "4ba23afdc466b2957806885ae5ad6cca934c3ef3d7508a2d7d8bef2224b2ac95",
      "preparedSha256": "fe4254710f4eb21f204c3af461ada8e208dc009bc78c9c9a23be84802fa20581",
      "scalarInvSha256": "6875d1f18ca03137eda8c5d67c0713418fadad426936f42333d9a5b357721ebc",
      "scalarMeanSha256": "7547f89f25f170e97e4424ba41733931c8f1af3080eebb325c0824ee1052d8ba"
    }
  },
  "schema": "ctm_research_candidate_v3",
  "standard": {
    "artifactSha256": "e338506ddf14177bec27cfe174670bd9dcac333c26b30416b9f0c76717392b0d",
    "sources": {
      "HP": "8f96a517b381d8bccce4ccceb758da07916e4a8110a58f65e1a2e0a57e9f184c",
      "downstream": "9bbb1a5657aad4ff9b0dce0cf257037db204f8396dc32c9c97b65bc5b285f9ea",
      "maxHP": "f2e6f6901b08e19c01eeff5054a0d7c36c8af67998f9b3a224bb24a111b8d539",
      "potion": "d52457133790b9c0766d5e604dc92fbe6337f286e0e2e450690d175eb802e04d",
      "survival": "125fd3d76359527e515f25c70994b2ac900f8f419c03c6dd53271a8f34b49e41"
    }
  },
  "supportCensus": {
    "allSupportedIndexSha256": "1069df0b968aab886c653292a5b8fd81e045f5d3ffd6d88dfd4c61dfc4b91bcf",
    "testSupportedIndexSha256": "8c5cdbfa4d23b57d24bbfff5d66a17289539c1aeb656017bae94ce2abb41de8f"
  }
}
)json";
constexpr char kA20CandidateManifestSha256[]="00bb4da6eb9b3117feb0579356436a96f7315ea28a8f3d1f29fd10b827c254ea";
// ADR-0059: the same stack with the §672 HP-head fine-tune of its fast artifact (bdbfafa6: only the five HP-head
// tensors differ from ae785ec2, so it predicts the same deaths). These are the exact bytes of its research-candidate
// manifest, models/candidates/ctm_finetune_hp_pathb_a20_v1.manifest.json.
constexpr char kA20HpFinetuneManifest[]=R"json({
  "activeLizard": {
    "candidateId": "active-lizard-mechanical-q-learned-r-t2",
    "candidateManifestSha256": "15da76f4ab3d8bdf74f04f17176fcdc4f6a1fe5ea792497a2e3cf12b29964617",
    "frozenQrArtifactSha256": "3ca66c941904fa86ec9caec87210529a207eabaa39851f565c773605b8b9ca4c",
    "rModel": {
      "featureMean": [
        0.7381432442056437
      ],
      "featureScale": [
        0.25821602861152476
      ],
      "standardizedCoefficients": [
        1.9390933205559342,
        1.0438830448425434
      ]
    },
    "rModelSha256": "fa8170f9b0c36be814f7ad1178a5f135664cef82c98e8715d35080eeb4292456"
  },
  "bossSurvivalLogitShift": -0.18325317250506112,
  "candidateId": "pathb-a20",
  "capabilities": {
    "fast": {
      "escape": {
        "checkpointSha256": "9db82c3180751e27198bb47c5fa31fa935baa41d4e7579b1151f34662aac8df0"
      },
      "lizardBrew": {
        "rModel": {
          "featureMean": [
            0.7107754880552632
          ],
          "featureScale": [
            0.26616081999875596
          ],
          "standardizedCoefficients": [
            2.073495688086136,
            0.9809218525066958
          ]
        }
      },
      "lizardFairy": {},
      "writhingRitual": {}
    },
    "standard": {
      "escape": {
        "checkpointSha256": "fed45e004991422ea676fae3b8749586e8c7f56400eaa3901f652d23762c3b3b"
      },
      "writhingRitual": {}
    }
  },
  "domainSha256": "011fd040cce01c69497af2a07c737f8f1a2e753680ab02a298939f8b90d7a4b7",
  "fast": {
    "artifactSha256": "bdbfafa6823adc52ff240dae5cbd2ba224aca145f2182bedf79fe0dc8cf6571b",
    "downstreamCheckpointSha256": "43242a584e6c6aa1c3e50f215deec98933d5d383c94abe32eeb6b4a968cb3c40",
    "maxHpHpCheckpointSha256": "7e068cd3b0958ae48dfb7eb7e8c9ac3aaf8fb3407033ecd1535106d50aacc3a7",
    "potionSpecialistCheckpointSha256": "3a41c06be0db9912089c1454b01790155ce0700d460eeb4c650899854e8151c8",
    "survival": {
      "checkpointSha256": "7e068cd3b0958ae48dfb7eb7e8c9ac3aaf8fb3407033ecd1535106d50aacc3a7",
      "preparedManifestSha256": "4ba23afdc466b2957806885ae5ad6cca934c3ef3d7508a2d7d8bef2224b2ac95",
      "preparedSha256": "fe4254710f4eb21f204c3af461ada8e208dc009bc78c9c9a23be84802fa20581",
      "scalarInvSha256": "6875d1f18ca03137eda8c5d67c0713418fadad426936f42333d9a5b357721ebc",
      "scalarMeanSha256": "7547f89f25f170e97e4424ba41733931c8f1af3080eebb325c0824ee1052d8ba"
    }
  },
  "schema": "ctm_research_candidate_v3",
  "standard": {
    "artifactSha256": "e338506ddf14177bec27cfe174670bd9dcac333c26b30416b9f0c76717392b0d",
    "sources": {
      "HP": "8f96a517b381d8bccce4ccceb758da07916e4a8110a58f65e1a2e0a57e9f184c",
      "downstream": "9bbb1a5657aad4ff9b0dce0cf257037db204f8396dc32c9c97b65bc5b285f9ea",
      "maxHP": "f2e6f6901b08e19c01eeff5054a0d7c36c8af67998f9b3a224bb24a111b8d539",
      "potion": "d52457133790b9c0766d5e604dc92fbe6337f286e0e2e450690d175eb802e04d",
      "survival": "125fd3d76359527e515f25c70994b2ac900f8f419c03c6dd53271a8f34b49e41"
    }
  },
  "supportCensus": {
    "allSupportedIndexSha256": "1069df0b968aab886c653292a5b8fd81e045f5d3ffd6d88dfd4c61dfc4b91bcf",
    "testSupportedIndexSha256": "8c5cdbfa4d23b57d24bbfff5d66a17289539c1aeb656017bae94ce2abb41de8f"
  }
}
)json";
constexpr char kA20HpFinetuneManifestSha256[]="31bb21f7ace7e3cd440136cf0799dbae1e0fbc2964d00bfa7bac8e21124e0a5c";
const nlohmann::json &a20Boss470Identity() {
    static const std::unique_ptr<const nlohmann::json> identity=
        parseEmbeddedManifest(kA20CandidateManifest,kA20CandidateManifestSha256);
    return *identity;
}
const nlohmann::json &a20HpFinetuneIdentity() {
    static const std::unique_ptr<const nlohmann::json> identity=
        parseEmbeddedManifest(kA20HpFinetuneManifest,kA20HpFinetuneManifestSha256);
    return *identity;
}
// The built-in A20 stack (STS_CTM_A20_HP_FINETUNE): an artifact declaring pathb-a20 loads under it when no research
// manifest names that candidate, and it must be one of that stack's artifacts.
const nlohmann::json &a20CandidateIdentity() {
    return a20HpFinetune()?a20HpFinetuneIdentity():a20Boss470Identity();
}
const nlohmann::json *researchCandidateIdentity() {
    static const std::unique_ptr<const nlohmann::json> identity=loadResearchCandidateIdentity();
    return identity.get();
}
}
}
