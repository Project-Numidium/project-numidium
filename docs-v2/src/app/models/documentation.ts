export interface MemberDocumentation {
  description: string;
  parameters: Map<string, string>;
  parameterIntro: string;
  returns: string;
  extra: string;
}

export interface Documentation {
  introduction: string;
  placements: Map<string, string>;
  members: Map<string, MemberDocumentation>;
}
